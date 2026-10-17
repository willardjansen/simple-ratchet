/*
    Simple Ratchet -- splits each MIDI note into a run of repeats.
    Copyright (C) 2026 Willard Jansen

    This program is free software: you can redistribute it and/or modify it under the
    terms of the GNU Affero General Public License as published by the Free Software
    Foundation, either version 3 of the License, or (at your option) any later version.

    This program is distributed in the hope that it will be useful, but WITHOUT ANY
    WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
    PARTICULAR PURPOSE. See the GNU Affero General Public License for more details.

    You should have received a copy of the GNU Affero General Public License along with
    this program. If not, see <https://www.gnu.org/licenses/>.
*/

#pragma once

// The VST3 SDK interfaces this plugin talks to directly. Only the interface headers --
// nothing here may need an SDK .cpp, because the plugin build does not compile them.
// Include from .cpp files only.

#include <juce_core/juce_core.h>

#include <cstring>  // before any Steinberg header; see juce_VST3Headers.h

JUCE_BEGIN_IGNORE_WARNINGS_MSVC (4100 4127 4244 4267)
JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE ("-Wnon-virtual-dtor",
                                     "-Wzero-as-null-pointer-constant",
                                     "-Wshadow",
                                     "-Wsign-conversion",
                                     "-Wconversion",
                                     "-Wextra-semi",
                                     "-Wpragma-pack",
                                     "-Wunused-parameter")

#include <pluginterfaces/base/funknown.h>
#include <pluginterfaces/vst/ivstevents.h>
#include <pluginterfaces/vst/ivstnoteexpression.h>
#include <pluginterfaces/vst/vsttypes.h>

JUCE_END_IGNORE_WARNINGS_GCC_LIKE
JUCE_END_IGNORE_WARNINGS_MSVC
