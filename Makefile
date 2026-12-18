# Targets: all (default), clean, distclean (also removes the compiled CaDiCaL)
CXX      ?= c++
CXXFLAGS ?= -std=c++20 -O3 -DNDEBUG
WARN     := -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion
CADICAL  := lib/cadical-2.1.3
GLUCOSE  := lib/glucose
INC      := -Isrc -isystem $(CADICAL)/src -isystem $(GLUCOSE)

SRC := src/main.cpp src/graph/af.cpp src/graph/algorithms.cpp src/io/parser.cpp \
       src/dspr/preprocess.cpp src/dspr/witness.cpp src/dspr/encoding.cpp \
       src/dspr/dspr_solver.cpp src/dspr/refute.cpp src/dspr/stable_search.cpp \
       src/sat/sat_solver.cpp src/sat/interleaved_solver.cpp
GLU := $(GLUCOSE)/core/Solver.cc $(GLUCOSE)/core/lcm.cc $(GLUCOSE)/utils/System.cc \
       $(GLUCOSE)/utils/Options.cc $(GLUCOSE)/simp/SimpSolver.cc
OBJ := $(SRC:%.cpp=build/%.o) $(GLU:%.cc=build/%.o)
LIB := $(CADICAL)/build/libcadical.a

.PHONY: all clean distclean

all: build/taas-doom

build/taas-doom: $(OBJ) $(LIB)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) $^ -o $@

$(LIB):
	cd $(CADICAL) && ./configure -O3 && $(MAKE)

build/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(WARN) $(INC) -MMD -MP -c $< -o $@

# third-party code: no project warnings
build/$(GLUCOSE)/%.o: $(GLUCOSE)/%.cc
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -w -I$(GLUCOSE) -c $< -o $@

clean:
	rm -rf build

distclean: clean
	rm -rf $(CADICAL)/build $(CADICAL)/makefile $(CADICAL)/src/makefile $(CADICAL)/src/configure

-include $(OBJ:.o=.d)
