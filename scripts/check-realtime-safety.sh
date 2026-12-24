#!/bin/bash
# Real-time safety checker for Poly audio-thread code.
# Scans processor and engine files for RT-unsafe operations.
# Suppress false positives with '// RT-SAFE-OK' on the same line.

set -euo pipefail

ERRORS=0

# region:rt-scope
# Files in the audio-thread call chain:
#   process() -> renderRange() -> euclidean(), deterministicRand()
#   process() -> resolveMacros(), resolveConstraints(), interpolateGrooveState(),
#                SceneChainState::update()  (plugin/source/processor.cpp process())
#   renderPiece() -> renderRange()  (engine/src/piece.cpp; no host calls it before
#                groove-spec-v2 M003)
#   renderRange() -> computeEnvelopePhase(), evaluateShapeFull()  (engine.cpp per-envelope loop)
# M049 S07 (E8): scene/macro/constraint/envelope added — all four are live on the
# audio thread but were previously ungated.
RT_FILES=(
    plugin/source/processor.cpp
    plugin/source/processor.h
    engine/src/engine.cpp
    engine/src/euclidean.cpp
    engine/src/scene.cpp
    engine/src/macro.cpp
    engine/src/constraint.cpp
    engine/src/envelope.cpp
    engine/src/piece.cpp
    engine/include/poly/engine.h
    engine/include/poly/euclidean.h
    engine/include/poly/piece.h
    engine/include/poly/rng.h
    engine/include/poly/types.h
)

PATTERNS=(
    '\bnew\b'
    '\bdelete\b'
    '\bmalloc\b'
    '\bfree\b'
    '\bmake_unique\b'
    '\bmake_shared\b'
    '\bmutex\b'
    '\block_guard\b'
    '\bunique_lock\b'
    '\bscoped_lock\b'
    '\bthrow\b'
    '\bcatch\s*\('
    '\bcout\b'
    '\bcerr\b'
    '\bprintf\b'
    '\bfprintf\b'
    '\bfopen\b'
    '\bfwrite\b'
    '\bpush_back\b'
    '\bemplace_back\b'
    '\bresize\b'
    '\breserve\b'
    '\bstd::string\b'
    '\ballocateMessage\b'
    '\bsendMessage\b'
    # Loading a groove-spec document allocates in proportion to its period.
    '\bloadGrooveSpec\b'
    '\bloadGroovePiece\b'
    '\bgroovespec\b'
)
# endregion:rt-scope

for file in "${RT_FILES[@]}"; do
    if [ ! -f "$file" ]; then
        continue
    fi

    for pattern in "${PATTERNS[@]}"; do
        matches=$(grep -nE "$pattern" "$file" | grep -v 'RT-SAFE-OK' | grep -v '^\s*//' || true)
        if [ -n "$matches" ]; then
            while IFS= read -r line; do
                echo "RT-UNSAFE $file:$line"
                ERRORS=$((ERRORS + 1))
            done <<< "$matches"
        fi
    done
done

if [ $ERRORS -gt 0 ]; then
    echo ""
    echo "$ERRORS real-time safety violation(s) found."
    echo "Suppress false positives with '// RT-SAFE-OK' comment."
    exit 1
fi

echo "Real-time safety check passed."
