/*******************************************************************************
 BEGIN_JUCE_MODULE_DECLARATION

  ID:                 suite_core
  vendor:             visualhzr
  version:            0.1.0
  name:               Suite Core
  description:        Shared foundation for every plugin of the suite: theme
                      engine + editor, look and feel, widgets, realtime utils.
  dependencies:       juce_gui_extra, juce_audio_processors, juce_dsp
  minimumCppStandard: 20

 END_JUCE_MODULE_DECLARATION
*******************************************************************************/
#pragma once
#define SUITE_CORE_H_INCLUDED

#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include <atomic>
#include <array>
#include <cmath>
#include <complex>
#include <deque>
#include <functional>
#include <map>
#include <unordered_map>

#include "realtime/Realtime.h"
#include "system/CrashLog.h"
#include "theme/Theme.h"
#include "theme/ThemeManager.h"
#include "gui/Fonts.h"
#include "gui/Draw.h"
#include "gui/FramePacer.h"
#include "gui/FastRenderer.h"
#include "gui/GpuScene.h"
#include "gui/Scene.h"
#include "gui/Stage.h"
#include "gui/SuiteLookAndFeel.h"
#include "gui/Widgets.h"
#include "gui/ThemeEditor.h"
