// Stand-in for JUCE in pack builds: Vital's DSP headers include JuceHeader.h only for these macros.
#pragma once
#include <cstdint>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <memory>
#ifndef JUCE_LEAK_DETECTOR
  #define JUCE_LEAK_DETECTOR(Class)
  #define JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Class) Class(const Class&) = delete; Class& operator=(const Class&) = delete;
  #define JUCE_DECLARE_NON_COPYABLE(Class) Class(const Class&) = delete; Class& operator=(const Class&) = delete;
#endif
