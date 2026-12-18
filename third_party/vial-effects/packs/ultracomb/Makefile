# Builds ultracomb.so (Linux) / ultracomb.dylib (macOS) / ultracomb.dll (Windows, MinGW). Needs the Vital-derived source
# tree of a host for the DSP framework headers: make VITAL_SRC=/path/to/vialfx/src
VITAL_SRC ?= ../../../vialfx/src
SDK       := ../../sdk
FX        := ../../effects/ultracomb
OS        := $(shell uname -s)
ifeq ($(OS),Darwin)
  LIB := ultracomb.dylib
  LDFLAGS := -dynamiclib -arch x86_64 -arch arm64
  CXXARCH := -arch x86_64 -arch arm64
else ifneq (,$(findstring MINGW,$(OS)))
  LIB := ultracomb.dll
  LDFLAGS := -shared -static-libgcc -static-libstdc++
else
  LIB := ultracomb.so
  LDFLAGS := -shared -static-libstdc++ -static-libgcc -Wl,--exclude-libs,ALL -Wl,--no-undefined
endif
INC := -Ishim $(foreach d,common synthesis/framework synthesis/effects synthesis/utilities synthesis/lookups,-I$(VITAL_SRC)/$(d)) -I$(SDK) -I$(FX)
CXXFLAGS := -std=c++14 -O2 -fPIC -fvisibility=hidden -ffast-math -w -DNDEBUG -DVITAL_FX=1 -DHEADLESS=1 $(INC) $(CXXARCH)
ifneq ($(OS),Darwin)
  CXXFLAGS += -msse2
endif
SRC := pack_ultracomb.cpp $(FX)/ultracomb.cpp $(VITAL_SRC)/synthesis/effects/freq_shifter.cpp $(VITAL_SRC)/synthesis/framework/processor.cpp \
       $(VITAL_SRC)/synthesis/framework/value.cpp $(VITAL_SRC)/synthesis/framework/utils.cpp \
       $(VITAL_SRC)/synthesis/framework/processor_router.cpp $(VITAL_SRC)/synthesis/framework/feedback.cpp

all: $(LIB)
$(LIB): $(SRC) shim/JuceHeader.h
	$(CXX) $(CXXFLAGS) $(LDFLAGS) $(SRC) -o $@
clean:
	rm -f ultracomb.so ultracomb.dylib ultracomb.dll
