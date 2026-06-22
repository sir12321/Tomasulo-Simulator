# Compiler and flags
CXX = g++
CXXFLAGS = -std=c++17 -Wall

# ==========================================
# make compile FILE=<filename.cpp>
# ==========================================
compile:
	@echo "Compiling simulator:"
	$(CXX) $(CXXFLAGS) $(if $(FILE),$(FILE),main.cpp) Processor.cpp LoadProgram.cpp ExecutionUnit.cpp LoadStoreQueue.cpp BranchPredictor.cpp -o main
	@echo "Build successful, 'main' created."

# ==========================================
# make run FILE=<filename.s>
# ==========================================
run:
	@echo "No preprocessing required. Labels handled natively by LoadProgram.cpp."