# Host-side builds of the chord mode harnesses. No Arduino, no Teensy.
#   make -C tools run

CXX ?= g++
CXXFLAGS ?= -std=c++14 -O2 -Wall -Wextra -Wpedantic

all: chordtest keytest fxtest harmtest looptest

chordtest: chordtest.cpp ../NuEVI/chordvoicer.cpp ../NuEVI/chordvoicer.h
	$(CXX) $(CXXFLAGS) -o $@ chordtest.cpp ../NuEVI/chordvoicer.cpp

keytest: keytest.cpp ../NuEVI/keytracker.cpp ../NuEVI/keytracker.h ../NuEVI/chordvoicer.cpp ../NuEVI/chordvoicer.h
	$(CXX) $(CXXFLAGS) -o $@ keytest.cpp ../NuEVI/keytracker.cpp ../NuEVI/chordvoicer.cpp

fxtest: fxtest.cpp ../NuEVI/chordfx.cpp ../NuEVI/chordfx.h ../NuEVI/chordvoicer.cpp ../NuEVI/chordvoicer.h
	$(CXX) $(CXXFLAGS) -o $@ fxtest.cpp ../NuEVI/chordfx.cpp ../NuEVI/chordvoicer.cpp

harmtest: harmtest.cpp ../NuEVI/chordname.cpp ../NuEVI/chordname.h ../NuEVI/harmonizer.cpp ../NuEVI/harmonizer.h ../NuEVI/keytracker.cpp ../NuEVI/keytracker.h ../NuEVI/chordvoicer.cpp ../NuEVI/chordvoicer.h
	$(CXX) $(CXXFLAGS) -o $@ harmtest.cpp ../NuEVI/chordname.cpp ../NuEVI/harmonizer.cpp ../NuEVI/keytracker.cpp ../NuEVI/chordvoicer.cpp

looptest: looptest.cpp ../NuEVI/loopmirror.cpp ../NuEVI/loopmirror.h
	$(CXX) $(CXXFLAGS) -o $@ looptest.cpp ../NuEVI/loopmirror.cpp

.PHONY: all clean run
run: chordtest keytest fxtest harmtest looptest
	./chordtest
	./keytest
	./fxtest
	./harmtest
	./looptest

clean:
	rm -f chordtest keytest fxtest harmtest looptest
