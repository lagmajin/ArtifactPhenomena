CXXFLAGS = -std=c++17 -O3 -Wall -Wextra -pedantic
LDLIBS = -ltbb
ifneq ($(wildcard /workspace/deps/usr/include/tbb/parallel_for.h),)
CPPFLAGS += -I/workspace/deps/usr/include
LDLIBS = -l:libtbb.so.12
endif
ifeq ($(OS),Windows_NT)
LDLIBS = -ltbb12
endif
build/%: %.cpp phenomena.hpp film.hpp growth.hpp coil.hpp coffee.hpp mask.hpp surface.hpp layer.hpp
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@ $(LDLIBS)
.PHONY: all check
all: build/render
check: all build/test
	./build/test
	./build/render crystal 32 > /dev/null
	python3 test_cli.py

.PHONY: stress check-movies
stress: build/stress
	./build/stress
check-movies: all
	bash test_movies.sh
