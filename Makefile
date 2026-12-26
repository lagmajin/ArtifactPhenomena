CXXFLAGS = -std=c++17 -O3 -Wall -Wextra -pedantic
LDLIBS = -ltbb
ifneq ($(wildcard /workspace/deps/usr/include/tbb/parallel_for.h),)
CPPFLAGS += -I/workspace/deps/usr/include
LDLIBS = -l:libtbb.so.12
endif
ifeq ($(OS),Windows_NT)
LDLIBS = -ltbb12
endif
build/%: %.cpp phenomena.hpp film.hpp growth.hpp coil.hpp coffee.hpp mask.hpp surface.hpp layer.hpp liesegang.hpp ferro3d.hpp leidenfrost3d.hpp cavitation3d.hpp granular3d.hpp peel3d.hpp sinter3d.hpp paper3d.hpp dendrite3d.hpp buckling3d.hpp mycelium3d.hpp electromigration3d.hpp granular_dem.hpp buckling_mesh.hpp peel_sim.hpp cavitation_rp.hpp leidenfrost_sim.hpp electromigration_sim.hpp magnet_dem.hpp dendrite_hist.hpp mycelium_hist.hpp sinter_hist.hpp ink_hist.hpp
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@ $(LDLIBS)
.PHONY: all check
all: build/render
check: all build/test
	./build/test
	./build/render crystal 32 > /dev/null
	python3 test_cli.py
	python3 test_verify_movies.py
	python3 test_rayleigh_reference.py
	python3 test_bubble_mesh.py

.PHONY: stress check-movies gpu-parity
stress: build/stress
	./build/stress
check-movies: all
	bash test_movies.sh

# Needs a Vulkan compute device and glslangValidator; not part of check.
gpu-parity: build/gpu_parity gpu/crystal.spv gpu/ink.spv gpu/phase.spv gpu/mycelium.spv gpu/peel.spv gpu/magnet.spv gpu/cavitation.spv gpu/leidenfrost.spv gpu/sinter.spv gpu/granular.spv gpu/paper.spv gpu/electromigration.spv gpu/dendrite.spv gpu/buckling.spv gpu/reaction.spv gpu/spiral.spv gpu/sandpile.spv gpu/surface.spv build/surface_parity gpu/rust.spv gpu/cracks.spv build/growth_parity gpu/film.spv build/film_parity gpu/liesegang.spv build/liesegang_parity gpu/buckling3d.spv build/buckling3d_parity gpu/mycelium3d.spv build/mycelium3d_parity gpu/electromigration3d.spv build/electromigration3d_parity gpu/coffee.spv build/coffee_parity gpu/coil.spv build/coil_parity gpu/arc.spv build/arc_parity
	./build/gpu_parity crystal gpu/crystal.spv
	./build/gpu_parity ink gpu/ink.spv
	./build/gpu_parity phase gpu/phase.spv
	./build/gpu_parity mycelium gpu/mycelium.spv
	./build/gpu_parity peel gpu/peel.spv
	./build/gpu_parity magnet gpu/magnet.spv
	./build/gpu_parity cavitation gpu/cavitation.spv
	./build/gpu_parity leidenfrost gpu/leidenfrost.spv
	./build/gpu_parity sinter gpu/sinter.spv
	./build/gpu_parity granular gpu/granular.spv
	./build/gpu_parity paper gpu/paper.spv
	./build/gpu_parity electromigration gpu/electromigration.spv
	./build/gpu_parity dendrite gpu/dendrite.spv
	./build/gpu_parity buckling gpu/buckling.spv
	./build/gpu_parity reaction gpu/reaction.spv
	./build/gpu_parity spiral gpu/spiral.spv
	./build/gpu_parity sandpile gpu/sandpile.spv
	./build/surface_parity gpu/surface.spv
	./build/growth_parity gpu/rust.spv
	./build/growth_parity gpu/cracks.spv 1500 cracks
	./build/film_parity gpu/film.spv
	./build/liesegang_parity gpu/liesegang.spv
	./build/buckling3d_parity gpu/buckling3d.spv
	./build/mycelium3d_parity gpu/mycelium3d.spv
	./build/electromigration3d_parity gpu/electromigration3d.spv
	./build/coffee_parity gpu/coffee.spv
	./build/coil_parity gpu/coil.spv
	./build/arc_parity gpu/arc.spv
build/surface_parity: gpu/surface_parity.cpp gpu/surface.comp surface.hpp phenomena.hpp
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -I. gpu/surface_parity.cpp -o $@ -lvulkan-1 $(LDLIBS)
build/growth_parity: gpu/growth_parity.cpp gpu/rust.comp gpu/cracks.comp growth.hpp phenomena.hpp
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -I. gpu/growth_parity.cpp -o $@ -lvulkan-1 $(LDLIBS)
build/film_parity: gpu/film_parity.cpp gpu/film.comp film.hpp phenomena.hpp
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -I. gpu/film_parity.cpp -o $@ -lvulkan-1 $(LDLIBS)
build/liesegang_parity: gpu/liesegang_parity.cpp gpu/liesegang.comp liesegang.hpp phenomena.hpp
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -I. gpu/liesegang_parity.cpp -o $@ -lvulkan-1 $(LDLIBS)
build/buckling3d_parity: gpu/buckling3d_parity.cpp gpu/buckling3d.comp buckling3d.hpp phenomena.hpp
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -I. gpu/buckling3d_parity.cpp -o $@ -lvulkan-1 $(LDLIBS)
build/mycelium3d_parity: gpu/mycelium3d_parity.cpp gpu/mycelium3d.comp mycelium3d.hpp phenomena.hpp
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -I. gpu/mycelium3d_parity.cpp -o $@ -lvulkan-1 $(LDLIBS)
build/electromigration3d_parity: gpu/electromigration3d_parity.cpp gpu/electromigration3d.comp electromigration3d.hpp phenomena.hpp
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -I. gpu/electromigration3d_parity.cpp -o $@ -lvulkan-1 $(LDLIBS)
build/coffee_parity: gpu/coffee_parity.cpp gpu/coffee.comp coffee.hpp phenomena.hpp
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -I. gpu/coffee_parity.cpp -o $@ -lvulkan-1 $(LDLIBS)
build/coil_parity: gpu/coil_parity.cpp gpu/coil.comp coil.hpp phenomena.hpp
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -I. gpu/coil_parity.cpp -o $@ -lvulkan-1 $(LDLIBS)
build/arc_parity: gpu/arc_parity.cpp gpu/arc.comp growth.hpp phenomena.hpp
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -I. gpu/arc_parity.cpp -o $@ -lvulkan-1 $(LDLIBS)
build/gpu_parity: gpu/parity.cpp gpu/crystal.comp gpu/ink.comp gpu/phase.comp gpu/mycelium.comp gpu/peel.comp gpu/magnet.comp gpu/cavitation.comp gpu/leidenfrost.comp gpu/sinter.comp gpu/granular.comp gpu/paper.comp gpu/electromigration.comp gpu/dendrite.comp gpu/buckling.comp gpu/reaction.comp phenomena.hpp
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -I. gpu/parity.cpp -o $@ -lvulkan-1 $(LDLIBS)
gpu/%.spv: gpu/%.comp
	glslangValidator -V $< -o $@
