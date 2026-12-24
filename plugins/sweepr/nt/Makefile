# sweepr for the disting NT: makes build/sweepr.o, the file that goes on the module's MicroSD card.
#   make            (needs the GNU Arm Embedded toolchain, arm-none-eabi-c++, on the PATH;
#   make CXX=/path/to/arm-none-eabi-c++     or say where it is)
CXX := arm-none-eabi-c++
ROOT := ../../..
FLAGS := -std=c++20 -mcpu=cortex-m7 -mfpu=fpv5-d16 -mfloat-abi=hard -mthumb -fno-rtti -fno-exceptions \
	-fno-math-errno -fno-threadsafe-statics -fno-tree-loop-distribute-patterns -O2 -fPIC -Wall \
	-I$(ROOT)/third_party/distingnt/include -I$(ROOT)/plugins

build/sweepr.o: SweeprNt.cpp SweeprEngine.h Lfo.h ../src/core/BellShape.h ../src/core/TapeShape.h $(wildcard $(ROOT)/plugins/tapr/nt/*.h)
	mkdir -p build
	$(CXX) $(FLAGS) -c -o $@ $<

clean:
	rm -f build/sweepr.o

.PHONY: clean
