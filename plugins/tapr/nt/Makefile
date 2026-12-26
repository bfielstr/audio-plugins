# tapr for the disting NT: makes build/tapr.o, the file that goes on the module's MicroSD card.
#   make            (needs the GNU Arm Embedded toolchain, arm-none-eabi-c++, on the PATH;
#   make CXX=/path/to/arm-none-eabi-c++     or say where it is)
CXX := arm-none-eabi-c++
ROOT := ../../..
FLAGS := -std=c++20 -mcpu=cortex-m7 -mfpu=fpv5-d16 -mfloat-abi=hard -mthumb -fno-rtti -fno-exceptions \
	-fno-math-errno -fno-threadsafe-statics -fno-tree-loop-distribute-patterns -O2 -fPIC -Wall \
	-I$(ROOT)/third_party/distingnt/include -I$(ROOT)/plugins

build/tapr.o: TaprNt.cpp NtEngine.h NtMath.h NtPresets.h ../src/core/CutShape.h $(ROOT)/plugins/sweepr/src/core/TapeShape.h
	mkdir -p build
	$(CXX) $(FLAGS) -c -o $@ $<

clean:
	rm -f build/tapr.o

.PHONY: clean
