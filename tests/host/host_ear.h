// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2024-2026 Jim Kennedy
#pragma once

#include "pluginterfaces/vst/ivsteditcontroller.h"

namespace poly {
namespace test {

// Counts what the controller tells the host.
class HostEar : public Steinberg::Vst::IComponentHandler, public Steinberg::Vst::IComponentHandler2 {
public:
    virtual ~HostEar() = default;

    int edits = 0;
    int valuesChanged = 0;
    int dirty = 0;

    Steinberg::tresult PLUGIN_API beginEdit(Steinberg::Vst::ParamID) override { return ++edits, Steinberg::kResultOk; }
    Steinberg::tresult PLUGIN_API performEdit(Steinberg::Vst::ParamID, Steinberg::Vst::ParamValue) override {
        return ++edits, Steinberg::kResultOk;
    }
    Steinberg::tresult PLUGIN_API endEdit(Steinberg::Vst::ParamID) override { return ++edits, Steinberg::kResultOk; }
    Steinberg::tresult PLUGIN_API restartComponent(Steinberg::int32 flags) override {
        if (flags & Steinberg::Vst::kParamValuesChanged)
            ++valuesChanged;
        return Steinberg::kResultOk;
    }
    Steinberg::tresult PLUGIN_API setDirty(Steinberg::TBool state) override {
        if (state)
            ++dirty;
        return Steinberg::kResultOk;
    }
    Steinberg::tresult PLUGIN_API requestOpenEditor(Steinberg::FIDString) override { return Steinberg::kResultFalse; }
    Steinberg::tresult PLUGIN_API startGroupEdit() override { return ++edits, Steinberg::kResultOk; }
    Steinberg::tresult PLUGIN_API finishGroupEdit() override { return ++edits, Steinberg::kResultOk; }

    // It lives on the test's stack, longer than the plug-in.
    Steinberg::uint32 PLUGIN_API addRef() override { return 1000; }
    Steinberg::uint32 PLUGIN_API release() override { return 1000; }
    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID iid, void** object) override {
        *object = nullptr;
        if (Steinberg::FUnknownPrivate::iidEqual(iid, Steinberg::Vst::IComponentHandler::iid) ||
            Steinberg::FUnknownPrivate::iidEqual(iid, Steinberg::FUnknown::iid))
            *object = static_cast<Steinberg::Vst::IComponentHandler*>(this);
        else if (Steinberg::FUnknownPrivate::iidEqual(iid, Steinberg::Vst::IComponentHandler2::iid))
            *object = static_cast<Steinberg::Vst::IComponentHandler2*>(this);
        return *object ? Steinberg::kResultOk : Steinberg::kNoInterface;
    }
};

} // namespace test
} // namespace poly
