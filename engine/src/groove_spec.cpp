// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy
#include "poly/groove_spec.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include <groovespec/capabilities.h>
#include <groovespec/document.h>
#include <groovespec/evaluate.h>
#include <groovespec/perform.h>
#include <groovespec/pulse.h>

#include "poly/lane_name.h"
#include "poly/piece.h"

namespace poly {

namespace {

// The velocity of a plain hit, and of each accent level, strongest first. They are what a
// person can tell apart by ear, so no step is smaller than the one below it.
constexpr uint8_t kSpecVelocity = 64;
constexpr std::array<uint8_t, 4> kSpecAccentVelocities = {110, 90, 80, 72};

// The strength that raises a plain hit to this velocity. It undoes computeStepVelocity().
constexpr float accentStrength(uint8_t velocity) {
    return static_cast<float>(velocity - kSpecVelocity) /
           (kAccentVelocityBoost * static_cast<float>(127 - kSpecVelocity));
}
static_assert(accentStrength(kSpecAccentVelocities[0]) <= kMaxAccent);

SpecRefusal copyRefusal(const groovespec::Refusal& refusal) {
    SpecRefusal copy;
    copy.kind = refusal.kind;
    copy.reason = refusal.reason;
    copy.lane = refusal.lane;
    copy.pointer = refusal.pointer.value_or("");
    copy.hasPointer = refusal.pointer.has_value();
    copy.line = static_cast<int64_t>(refusal.line);
    copy.column = static_cast<int64_t>(refusal.column);
    return copy;
}

std::vector<SpecRefusal> copyRefusals(const std::vector<groovespec::Refusal>& refused) {
    std::vector<SpecRefusal> refusals;
    refusals.reserve(refused.size());
    for (const auto& refusal : refused)
        refusals.push_back(copyRefusal(refusal));
    return refusals;
}

SpecRefusal refusal(std::string kind, std::string reason) {
    SpecRefusal made;
    made.kind = std::move(kind);
    made.reason = std::move(reason);
    return made;
}

std::vector<SpecRefusal> tooLarge() {
    return {refusal("too-large",
                    "the file is larger than " + std::to_string(kMaxSpecBytes / 1024) + " KB, the most Poly reads")};
}

// The declaration is Poly's own text, and the tests read it, so it always reads.
groovespec::Capabilities declaredCapabilities() {
    return std::get<groovespec::Capabilities>(groovespec::readCapabilities(grooveSpecCapabilities()));
}

// How much groove-spec may work out for a document. It evaluates every lane of every
// passage before it checks what Poly declares, in up to about 6 bytes for each pulse, and
// the browser's engine has 16 MB. Eight lanes at the default limit fit; many more do not.
constexpr int64_t kMaxWorkForMany = int64_t{1} << 20;

groovespec::Limits workLimits(const groovespec::Document& document) {
    groovespec::Limits limits;
    if (!document.arrangement.empty() || document.lanes.size() > static_cast<size_t>(kMaxLanes))
        limits.maxWork = kMaxWorkForMany;
    return limits;
}

// The same for a document's text. One that does not read is never evaluated, so it needs
// no limit.
groovespec::Limits workLimits(std::string_view text) {
    const auto read = groovespec::read(text);
    const auto* document = std::get_if<groovespec::Document>(&read);
    return document ? workLimits(*document) : groovespec::Limits{};
}

// One note for each drum name in lane_name.cpp. The names themselves stay there.
constexpr std::array<int16_t, 19> kNamedNotes = {36, 37, 38, 39, 42, 45, 46, 49, 56, 60,
                                                 63, 65, 67, 70, 73, 75, 76, 78, 81};

// For lanes whose names say nothing, in the order the Init preset uses. There is one
// for every lane, so a free one is always left.
constexpr std::array<int16_t, kMaxLanes> kOtherNotes = {36, 38, 42, 45, 46, 39, 43, 50};

// "Hi-Hat", "hi_hat" and "hihat" are one name to a person. Documents cannot put a
// space in a name, but laneName() does.
std::string plainName(std::string_view name) {
    std::string plain;
    for (const char c : name) {
        if (c == ' ' || c == '-' || c == '_')
            continue;
        plain.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
    }
    return plain;
}

// The note of the drum this name names, or -1.
int16_t namedNote(std::string_view name) {
    const std::string plain = plainName(name);
    for (const int16_t note : kNamedNotes)
        if (plain == plainName(noteLabel(note)) || plain == plainName(laneName(note)))
            return note;
    return -1;
}

// A different note for every lane, given their names. Lanes named after a drum come
// first, so an unknown name written earlier cannot take a drum's note. When two lanes
// name one drum, the first keeps it.
std::vector<int16_t> notesFor(const std::vector<std::string>& lanes) {
    std::vector<int16_t> notes(lanes.size());
    std::array<bool, 128> used{};
    std::vector<size_t> unnamed;
    const auto give = [&notes, &used](size_t lane, int16_t note) {
        notes[lane] = note;
        used[static_cast<size_t>(note)] = true;
    };
    for (size_t i = 0; i < lanes.size(); ++i) {
        const int16_t note = namedNote(lanes[i]);
        if (note >= 0 && !used[static_cast<size_t>(note)])
            give(i, note);
        else
            unnamed.push_back(i);
    }
    size_t next = 0;
    for (const size_t lane : unnamed) {
        while (used[static_cast<size_t>(kOtherNotes[next])])
            ++next;
        give(lane, kOtherNotes[next]);
    }
    return notes;
}

// The refusal that says a document is a groove and not a piece.
constexpr const char* kNoArrangement = "no-arrangement";

// What the plug-in shows of a lane's name.
constexpr size_t kLaneNameLength = 15;

// Copies the lanes' names, shortening those too long to show. Names that fit are
// placed first, so a shortened one can never take the name another lane really has.
// groove-spec allows only ASCII in a name, so a cut cannot split a character, and no
// '~', so a numbered name cannot repeat a written one.
void assignNames(std::array<std::string, kMaxLanes>& names, std::vector<std::string>& notices,
                 const std::vector<std::string>& lanes) {
    for (size_t i = 0; i < lanes.size(); ++i)
        if (lanes[i].size() <= kLaneNameLength)
            names[i] = lanes[i];
    for (size_t i = 0; i < lanes.size(); ++i) {
        const std::string& written = lanes[i];
        if (written.size() <= kLaneNameLength)
            continue;
        std::string shown = written.substr(0, kLaneNameLength);
        for (int n = 2; std::find(names.begin(), names.end(), shown) != names.end(); ++n) {
            const std::string mark = "~" + std::to_string(n);
            shown = written.substr(0, kLaneNameLength - mark.size()) + mark;
        }
        names[i] = shown;
        notices.push_back("Lane \"" + written + "\" is shown as \"" + shown + "\", because names are cut to " +
                          std::to_string(kLaneNameLength) + " characters.");
    }
}

// Fills a lane that holds its defaults. The two values set to 0 are the only
// defaults that vary a timeline lane's hits.
void fillLane(LaneConfig& lane, const groovespec::PerformedLane& performed) {
    const auto hits = groovespec::reduce(performed.hits);
    lane.timeline = true;
    lane.cycle.steps = static_cast<int>(hits.onsets.period);
    lane.cycle.subdivision = static_cast<int>(performed.pulse.den);
    lane.fixedPatternLength = lane.cycle.steps;
    lane.hitCount = static_cast<int>(hits.onsets.pulses.size()); // for the editor's display
    lane.baseVelocity = kSpecVelocity;
    lane.emphasisProb = 0.0f;
    lane.velocitySpread = 0.0f;
    for (size_t i = 0; i < hits.onsets.pulses.size(); ++i) {
        const auto step = static_cast<size_t>(hits.onsets.pulses[i]);
        lane.fixedPattern[step] = true;
        // Poly declares as many levels as there are velocities, so a level has one.
        if (hits.levels[i] != 0)
            lane.accents.steps[step] = accentStrength(kSpecAccentVelocities[static_cast<size_t>(hits.levels[i] - 1)]);
    }
}

// Every surface expects a lane to show, so a groove with no lanes is one, switched off.
void giveLanes(GrooveState& groove, size_t count) {
    for (size_t i = 0; i < groove.lanes.size(); ++i)
        groove.lanes[i].id = static_cast<int>(i);
    groove.activeLaneCount = std::max(1, static_cast<int>(count));
    if (count == 0)
        groove.lanes[0].active = false;
}

// A pulse is a fraction of a whole note, and the engine counts in quarter notes.
double quarterNotes(const groovespec::Time& time) {
    return 4.0 * static_cast<double>(time.num) / static_cast<double>(time.den);
}

double barInQuarters(const groovespec::EvaluatedMeter& meter) {
    return 4.0 * static_cast<double>(meter.bar) * static_cast<double>(meter.pulse.num) /
           static_cast<double>(meter.pulse.den);
}

double lengthInQuarters(const std::vector<groovespec::PlacedPassage>& entries) {
    return entries.empty() ? 0.0 : quarterNotes(entries.back().start) + quarterNotes(entries.back().length);
}

// What a piece needs that Poly has not got, and groove-spec's declaration cannot say.
std::vector<SpecRefusal> beyondPieceLimits(const groovespec::Performance& performance) {
    std::vector<SpecRefusal> refusals;
    const auto over = [](const std::string& needs, int limit) {
        return needs + "; this engine's limit is " + std::to_string(limit);
    };
    if (performance.passages.size() > static_cast<size_t>(kMaxPassages))
        refusals.push_back(refusal(
            "too-many-passages",
            over("the document has " + std::to_string(performance.passages.size()) + " passages", kMaxPassages)));
    if (performance.arrangement.size() > static_cast<size_t>(kMaxPieceEntries))
        refusals.push_back(
            refusal("too-many-entries",
                    over("the arrangement has " + std::to_string(performance.arrangement.size()) + " entries",
                         kMaxPieceEntries)));
    // Rounded up, so that a piece a little too long never reads as one that fits. The
    // bound keeps the conversion defined for lengths no 64-bit number holds.
    const double wholeNotes = lengthInQuarters(performance.arrangement) / 4.0;
    if (wholeNotes > kMaxPieceWholeNotes) {
        const auto needs = static_cast<int64_t>(std::min(std::ceil(wholeNotes), 9.0e18));
        refusals.push_back(refusal(
            "too-long", over("the arrangement lasts " + std::to_string(needs) + " whole notes", kMaxPieceWholeNotes)));
    }
    return refusals;
}

// Fills an empty piece from a performance within every limit. `lanes` is every lane of the
// document, in the order written.
void fillPiece(Piece& piece, const groovespec::Performance& performance, const std::vector<std::string>& lanes) {
    const auto notes = notesFor(lanes);
    const auto& passages = performance.passages;
    piece.passageCount = static_cast<int>(passages.size());
    for (size_t p = 0; p < passages.size(); ++p) {
        GrooveState& groove = piece.passages[p];
        giveLanes(groove, lanes.size());
        for (size_t l = 0; l < lanes.size(); ++l) {
            groove.lanes[l].midiNote = notes[l];
            const auto played = std::find_if(passages[p].lanes.begin(), passages[p].lanes.end(),
                                             [&](const auto& lane) { return lane.name == lanes[l]; });
            groove.lanes[l].active = played != passages[p].lanes.end();
            if (groove.lanes[l].active)
                fillLane(groove.lanes[l], *played);
        }
    }
    piece.entryCount = static_cast<int>(performance.arrangement.size());
    for (size_t i = 0; i < performance.arrangement.size(); ++i) {
        const auto& placed = performance.arrangement[i];
        const auto passage = std::find_if(passages.begin(), passages.end(),
                                          [&](const auto& candidate) { return candidate.name == placed.passage; });
        piece.entries[i].passage = static_cast<int>(std::distance(passages.begin(), passage));
        piece.entries[i].startPpq = quarterNotes(placed.start);
        piece.entries[i].lengthPpq = quarterNotes(placed.length);
    }
    piece.lengthPpq = lengthInQuarters(performance.arrangement);
}

} // namespace

// maxLanes and maxPeriod are kMaxLanes and kMaxSteps, and the pulses are the values
// the plug-in's Subdivision parameter takes. tests/groove_spec_tests.cpp fails when
// any of them disagree.
std::string_view grooveSpecCapabilities() {
    return R"({
  "capabilitiesVersion": 2,
  "operators": ["euclid", "residue", "cells", "fixed", "union", "intersect", "complement", "rotate", "ref"],
  "accent": true,
  "accentLevels": 4,
  "arrangement": true,
  "maxLanes": 8,
  "maxPeriod": 64,
  "pulses": ["1/1", "1/2", "1/4", "1/8", "1/16"]
})";
}

std::variant<LoadedSpec, std::vector<SpecRefusal>> loadGrooveSpec(std::string_view document) {
    if (document.size() > kMaxSpecBytes)
        return tooLarge();
    auto capabilities = declaredCapabilities();
    capabilities.arrangement = false; // a groove has no room for one; loadGroovePiece() does
    const auto performed = groovespec::perform(document, capabilities, workLimits(document));
    if (const auto* refused = std::get_if<std::vector<groovespec::Refusal>>(&performed))
        return copyRefusals(*refused);

    // The check above has held the lane count to kMaxLanes, and every reduced period
    // to kMaxSteps, so what follows cannot run past an array.
    const auto& lanes = std::get<groovespec::Performance>(performed).lanes;
    LoadedSpec loaded;
    giveLanes(loaded.groove, lanes.size());
    std::vector<std::string> names;
    for (const auto& lane : lanes)
        names.push_back(lane.name);
    const auto notes = notesFor(names);
    for (size_t i = 0; i < lanes.size(); ++i) {
        fillLane(loaded.groove.lanes[i], lanes[i]);
        loaded.groove.lanes[i].midiNote = notes[i];
    }
    assignNames(loaded.laneNames, loaded.notices, names);
    return loaded;
}

std::variant<LoadedPiece, std::vector<SpecRefusal>> loadGroovePiece(std::string_view text) {
    if (text.size() > kMaxSpecBytes)
        return tooLarge();
    // A performance gives only the lanes each passage plays. The document gives them all,
    // in the order written. It is dropped before the performance takes its memory.
    std::vector<std::string> lanes;
    groovespec::Limits limits;
    {
        const auto read = groovespec::read(text);
        if (const auto* document = std::get_if<groovespec::Document>(&read)) {
            if (document->arrangement.empty())
                return std::vector<SpecRefusal>{refusal(kNoArrangement, "the document has no arrangement")};
            limits = workLimits(*document);
            for (const auto& lane : document->lanes)
                lanes.push_back(lane.name);
        }
    }

    auto performed = groovespec::perform(text, declaredCapabilities(), limits);
    std::vector<SpecRefusal> refusals;
    if (const auto* refused = std::get_if<std::vector<groovespec::Refusal>>(&performed)) {
        refusals = copyRefusals(*refused);
        // Something Poly lacks hides the performance. The limits below are more reasons, so
        // it is worked out again without asking. Any other refusal comes back as it was.
        performed = groovespec::perform(text, {}, limits);
    }
    if (const auto* performance = std::get_if<groovespec::Performance>(&performed)) {
        auto beyond = beyondPieceLimits(*performance);
        std::move(beyond.begin(), beyond.end(), std::back_inserter(refusals));
    }
    if (!refusals.empty())
        return refusals;

    LoadedPiece loaded;
    const auto piece = std::make_shared<Piece>();
    const auto& performance = std::get<groovespec::Performance>(performed);
    fillPiece(*piece, performance, lanes);
    loaded.piece = piece;
    for (const auto& passage : performance.passages) {
        loaded.passageNames.push_back(passage.name);
        loaded.passageBarPpq.push_back(passage.meter ? barInQuarters(*passage.meter) : 0.0);
    }
    assignNames(loaded.laneNames, loaded.notices, lanes);
    return loaded;
}

namespace {

// Puts a groove in a scene and chooses the scenes. `undo` takes what was there.
void replaceScene(SceneState& scenes, SpecUndo& undo, int scene, const GrooveState& groove) {
    GrooveState& target = scene == 1 ? scenes.sceneB : scenes.sceneA;
    undo.isPiece = false;
    undo.piece = {};
    undo.scene = scene;
    undo.groove = target;
    undo.chosen = std::exchange(scenes.piece.chosen, false);
    target = groove;
}

} // namespace

SpecOutcome loadSpecDocument(SceneState& scenes, LoadedPiece& held, SpecUndo& undo, std::string_view document) {
    SpecOutcome outcome;
    auto asPiece = loadGroovePiece(document);
    if (auto* loaded = std::get_if<LoadedPiece>(&asPiece)) {
        outcome.isPiece = true;
        outcome.laneNames = loaded->laneNames;
        outcome.notices = loaded->notices;
        undo.scene = -1;
        undo.isPiece = true;
        undo.piece = std::exchange(held, std::move(*loaded));
        undo.chosen = std::exchange(scenes.piece.chosen, true);
        return outcome;
    }
    auto& refusals = std::get<std::vector<SpecRefusal>>(asPiece);
    if (refusals.size() != 1 || refusals[0].kind != kNoArrangement) {
        outcome.refusals = std::move(refusals);
        return outcome;
    }
    if (scenes.select == SceneSelect::Morph) {
        outcome.refusals.push_back(
            refusal("no-single-scene",
                    "Morph blends scenes A and B, and a spec replaces one of them. Choose scene A or B first"));
        return outcome;
    }
    auto asGroove = loadGrooveSpec(document);
    if (auto* refused = std::get_if<std::vector<SpecRefusal>>(&asGroove)) {
        outcome.refusals = std::move(*refused);
        return outcome;
    }
    auto& loaded = std::get<LoadedSpec>(asGroove);
    replaceScene(scenes, undo, scenes.select == SceneSelect::B ? 1 : 0, loaded.groove);
    outcome.laneNames = std::move(loaded.laneNames);
    outcome.notices = std::move(loaded.notices);
    return outcome;
}

bool copyPassage(SceneState& scenes, const LoadedPiece& held, SpecUndo& undo, int passage, int scene) {
    if (!held.piece || passage < 0 || passage >= held.piece->passageCount || (scene != 0 && scene != 1))
        return false;
    replaceScene(scenes, undo, scene, held.piece->passages[static_cast<size_t>(passage)]);
    scenes.select = scene == 1 ? SceneSelect::B : SceneSelect::A;
    return true;
}

bool undoSpecDocument(SceneState& scenes, LoadedPiece& held, SpecUndo& undo) {
    if (!undo.canGoBack())
        return false;
    if (undo.isPiece)
        held = std::move(undo.piece);
    else
        (undo.scene == 1 ? scenes.sceneB : scenes.sceneA) = undo.groove;
    scenes.piece.chosen = undo.chosen;
    undo.isPiece = false; // field by field: a whole empty SpecUndo is a third of the browser's stack
    undo.piece = {};
    undo.scene = -1;
    return true;
}

} // namespace poly
