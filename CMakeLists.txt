cmake_minimum_required(VERSION 3.10.0)

if (POLICY CMP0048)
  cmake_policy(SET CMP0048 NEW)
endif (POLICY CMP0048)

project(Opti++ VERSION 0.1.0.0)

# The whole library is built as C++23 (required by TK4CPP::Thread and std::expected).
set(OPTIPP_CXX_STD 23)
option(OPTIPP_WITH_THREADPOOL "Evaluate samples in parallel with TK4CPP::Thread" OFF)
option(OPTIPP_WITH_PROCESSPOOL "Evaluate samples in worker processes with TK4CPP::Process (ProcessPoolExecutor)" OFF)
option(OPTIPP_WITH_EXTERNAL "Objective functions that write files, run a program and read its text output (library OptiExternal, External.h)" OFF)

include(CTest)

set(PROJECT_VERSION_STRING "${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}.${PROJECT_VERSION_PATCH}.${PROJECT_VERSION_TWEAK}")
message( "Compiling version ${PROJECT_VERSION_STRING}" )
message( "Generating file include/version.h" )

file(WRITE include/version.h
"#define PRJ_VERSION ${PROJECT_VERSION_STRING}\n\
#define PRJ_VERSION_MAJOR ${PROJECT_VERSION_MAJOR}\n\
#define PRJ_VERSION_MINOR ${PROJECT_VERSION_MINOR}\n\
#define PRJ_VERSION_PATCH ${PROJECT_VERSION_PATCH}\n\
#define PRJ_VERSION_TWEAK ${PROJECT_VERSION_TWEAK}\n" )
#add_test(toDoTest toDo)

# Third-party code lives under 3rdParty/ (git submodules).
# Only the modules that are needed are built: Thread for the thread pool, Process for the process pool.
option(OPTIPP_WITH_PERSISTENCE "Save and resume samples, evaluations and Pareto fronts: JSON, XML (libxml2) and SQLite3 (TK4CPP::DB)" OFF)

# TK4CPP::Sampling is always built: the Sobol design strategy (DesignStrategy.h) needs it.
# TK4CPP defaults every module to ON, so the others are switched off here unless an option asks for them.
set(TK4CPP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(TK4CPP_BUILD_DOCS OFF CACHE BOOL "" FORCE)
foreach(mod UTILITY XML ZIP LOGGING JSON CSV JWT CRYPTO ENCODE DB SCHEDULER THREAD PROCESS)
	set(TK4CPP_BUILD_${mod} OFF CACHE BOOL "" FORCE)
endforeach()
set(TK4CPP_BUILD_SAMPLING ON CACHE BOOL "" FORCE)
set(TK4CPP_BUILD_THREAD ${OPTIPP_WITH_THREADPOOL} CACHE BOOL "" FORCE)
set(TK4CPP_BUILD_PROCESS ${OPTIPP_WITH_PROCESSPOOL} CACHE BOOL "" FORCE)
# Utility (needed by XML) depends on Thread, so persistence turns both on.
if (OPTIPP_WITH_PERSISTENCE)
	set(TK4CPP_BUILD_THREAD ON CACHE BOOL "" FORCE)
	foreach(mod UTILITY XML JSON DB)
		set(TK4CPP_BUILD_${mod} ON CACHE BOOL "" FORCE)
	endforeach()
endif()
# External evaluators need the process module (programs), the utility module (TempDirectory, which needs Thread)
# and the JSON module (OutputFormat::Json).
if (OPTIPP_WITH_EXTERNAL)
	set(TK4CPP_BUILD_THREAD ON CACHE BOOL "" FORCE)
	set(TK4CPP_BUILD_UTILITY ON CACHE BOOL "" FORCE)
	set(TK4CPP_BUILD_PROCESS ON CACHE BOOL "" FORCE)
	set(TK4CPP_BUILD_JSON ON CACHE BOOL "" FORCE)
endif()
add_subdirectory(3rdParty/TK4CPP)

# Numina (3rdParty/Numina, git submodule): header-only statistics and small dense linear algebra used by Sdi.
set(OPTIPP_NUMINA_DIR "${CMAKE_SOURCE_DIR}/3rdParty/Numina" CACHE PATH "Root of the Numina repository")
if(NOT EXISTS "${OPTIPP_NUMINA_DIR}/modules/linalg/include/numina/linalg/small_dense.hpp")
	message(FATAL_ERROR "Numina not found in ${OPTIPP_NUMINA_DIR}: run git submodule update --init 3rdParty/Numina")
endif()

# Oracle test: NSGA-II-cpp (3rdParty, C++23 with <print>, GCC >= 14 or Clang >= 18 with libc++).
option(OPTIPP_ORACLE_TESTS "Build the NSGA-II-cpp oracle test (needs C++23 <print>)" OFF)

#OPTION(BUILD_TYPE "Build tests." OFF)

#SET(BUILD_TYPE "Static" CACHE STRING "Static")

#SET_PROPERTY(CACHE BUILD_TYPE PROPERTY STRINGS "Static" "Shared" "Both") 

if(MSVC)
	set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /std:c++${OPTIPP_CXX_STD}")
elseif ("${CMAKE_CXX_COMPILER_ID}" MATCHES "^(GNU|Clang|AppleClang)$")
	# Clang must get the same -std flag as GCC: without it the compiler default (C++17) is used.
	set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -std=gnu++${OPTIPP_CXX_STD}")
	#SET_PROPERTY(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS "Debug" "Release" "RelWithDebInfo" "MinSizeRe") 
	set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall")
endif(MSVC)

file(GLOB AnalysisLib_src "src/*.cpp")
#message( ${AnalysisLib_src} )
#IF(${BUILD_TYPE} MATCHES "Static" OR ${BUILD_TYPE} MATCHES "Both")
	add_library(OptiLib STATIC ${AnalysisLib_src})
	target_link_libraries(OptiLib PUBLIC TK4CPP::Sampling)
	target_include_directories(OptiLib PUBLIC
		${OPTIPP_NUMINA_DIR}/modules/storage/include
		${OPTIPP_NUMINA_DIR}/modules/statistics/include
		${OPTIPP_NUMINA_DIR}/modules/linalg/include)

if (OPTIPP_WITH_THREADPOOL)
	target_link_libraries(OptiLib PUBLIC TK4CPP::Thread)
	target_compile_definitions(OptiLib PUBLIC OPTIPP_WITH_THREADPOOL)
endif()

if (OPTIPP_WITH_PROCESSPOOL)
	target_link_libraries(OptiLib PUBLIC TK4CPP::Process)
	target_compile_definitions(OptiLib PUBLIC OPTIPP_WITH_PROCESSPOOL)
endif()
	
	set_target_properties( OptiLib 
    PROPERTIES
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
	OUTPUT_NAME "OptiLib"
#	COMPILE_FLAGS "-m32" 
#	LINK_FLAGS "-m32"
)

#ENDIF()

#IF(${BUILD_TYPE} MATCHES "Shared" OR ${BUILD_TYPE} MATCHES "Both")
#	add_library(AnalysisLibShared SHARED ${AnalysisLib_src})


#set_target_properties( AnalysisLibShared
#    PROPERTIES
#    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
#    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
#    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
#	OUTPUT_NAME "AnalysisLib"
##	COMPILE_FLAGS "-m32" 
##	LINK_FLAGS "-m32"
#)
##ENDIF()

include_directories("include")
if(BUILD_TESTING)
	file(GLOB testFullFact_src "test/test_FullFactorial.cpp")
	add_executable(testFullFact  ${testFullFact_src})
	include_directories("../../include")
	target_link_libraries(testFullFact OptiLib) 
	
	file(GLOB testFullFact_RD_src "test/test_FullFactorial_RD.cpp")
	add_executable(testFullFact_RD  ${testFullFact_RD_src})
	include_directories("../../include")
	target_link_libraries(testFullFact_RD OptiLib) 
	
	file(GLOB testLatinHyper_src "test/test_LatinHypercube.cpp")
	add_executable(testLatinHyper  ${testLatinHyper_src})
	include_directories("../../include")
	target_link_libraries(testLatinHyper OptiLib) 

	add_test(NAME full_factorial COMMAND testFullFact)
	add_test(NAME full_factorial_rd COMMAND testFullFact_RD)
	add_test(NAME latin_hypercube COMMAND testLatinHyper)

	add_executable(testAlgorithms test/test_algorithms.cpp)
	target_link_libraries(testAlgorithms OptiLib)
	add_test(NAME algorithms COMMAND testAlgorithms)

	add_executable(testFullFactIndices test/test_FullFactorial_indices.cpp)
	target_link_libraries(testFullFactIndices OptiLib)
	add_test(NAME full_factorial_indices COMMAND testFullFactIndices)

	add_executable(testDumpFlags test/test_dump_flags.cpp)
	target_link_libraries(testDumpFlags OptiLib)
	add_test(NAME dump_flags COMMAND testDumpFlags)

	add_executable(testRobustObjectives test/test_robust_objectives.cpp)
	target_link_libraries(testRobustObjectives OptiLib)
	add_test(NAME robust_objectives COMMAND testRobustObjectives)

	add_executable(testBounds test/test_bounds.cpp)
	target_link_libraries(testBounds OptiLib)
	add_test(NAME bounds COMMAND testBounds)

	add_executable(testTechniqueParameters test/test_technique_parameters.cpp)
	target_link_libraries(testTechniqueParameters OptiLib)
	add_test(NAME technique_parameters COMMAND testTechniqueParameters)

	add_executable(testDistributedWire test/test_distributed_wire.cpp)
	target_link_libraries(testDistributedWire OptiLib)
	add_test(NAME distributed_wire COMMAND testDistributedWire)

	add_executable(testAmga test/test_amga.cpp)
	target_link_libraries(testAmga OptiLib)
	add_test(NAME amga COMMAND testAmga)

	add_executable(testAntColony test/test_antcolony.cpp)
	target_link_libraries(testAntColony OptiLib)
	add_test(NAME ant_colony COMMAND testAntColony)

	add_executable(testVais test/test_vais.cpp)
	target_link_libraries(testVais OptiLib)
	add_test(NAME vais COMMAND testVais)

	add_executable(testDesignStrategies test/test_design_strategies.cpp)
	target_link_libraries(testDesignStrategies OptiLib)
	add_test(NAME design_strategies COMMAND testDesignStrategies)

	add_executable(testDoePhase9 test/test_doe_phase9.cpp)
	target_link_libraries(testDoePhase9 OptiLib)
	add_test(NAME doe_phase9 COMMAND testDoePhase9)

	add_executable(testStationaryPoint test/test_stationary_point.cpp)
	target_link_libraries(testStationaryPoint OptiLib)
	add_test(NAME stationary_point COMMAND testStationaryPoint)

	add_executable(testSteepestPath test/test_steepest_path.cpp)
	target_link_libraries(testSteepestPath OptiLib)
	add_test(NAME steepest_path COMMAND testSteepestPath)

	add_executable(testBradleyLecithin test/test_bradley_lecithin.cpp)
	target_link_libraries(testBradleyLecithin OptiLib)
	add_test(NAME bradley_lecithin COMMAND testBradleyLecithin)

	add_executable(testThreeLevelCcd test/test_three_level_ccd.cpp)
	target_link_libraries(testThreeLevelCcd OptiLib)
	add_test(NAME three_level_ccd COMMAND testThreeLevelCcd)

	add_executable(testSdi test/test_sdi.cpp)
	target_link_libraries(testSdi OptiLib)
	add_test(NAME sdi COMMAND testSdi)
	add_executable(testCorrelatedSampling test/test_correlated_sampling.cpp)
	target_link_libraries(testCorrelatedSampling OptiLib)
	add_test(NAME correlated_sampling COMMAND testCorrelatedSampling)

	if (OPTIPP_WITH_PROCESSPOOL)
		add_executable(testProcessPool test/test_process_pool.cpp)
		target_link_libraries(testProcessPool OptiLib)
		add_test(NAME process_pool COMMAND testProcessPool)
	endif()

	if (OPTIPP_ORACLE_TESTS)
		set(NSGA2_DIR "${CMAKE_SOURCE_DIR}/3rdParty/NSGA-II-cpp/cpp")
		add_executable(oracleNsga2Cpp
			test/oracle/nsga2_cpp_oracle.cpp
			${NSGA2_DIR}/src/individual.cpp
			${NSGA2_DIR}/src/nsga2.cpp
			${NSGA2_DIR}/src/utils.cpp
			${NSGA2_DIR}/src/benchmark.cpp)
		target_include_directories(oracleNsga2Cpp PRIVATE ${NSGA2_DIR}/include)
		set_target_properties(oracleNsga2Cpp PROPERTIES CXX_STANDARD 23 CXX_STANDARD_REQUIRED ON)
		add_test(NAME oracle_nsga2_cpp COMMAND oracleNsga2Cpp)
	endif()
endif()

#configure_file(version.h.in version.h)

	add_executable(testOptAiNet test/test_optainet.cpp)
	target_link_libraries(testOptAiNet OptiLib)
	add_test(NAME optainet COMMAND testOptAiNet)

# Convergence of the optimisers on the closed-form test functions (test/TestFunctions.h).
add_executable(testBenchmarkFunctions test/test_benchmark_functions.cpp)
target_link_libraries(testBenchmarkFunctions OptiLib)
add_test(NAME benchmark_functions COMMAND testBenchmarkFunctions)

# Single entry point optimize() (test/test_optimize.cpp).
add_executable(testNsga2Binary test/test_nsga2_binary.cpp)
target_link_libraries(testNsga2Binary OptiLib)
add_test(NAME nsga2_binary COMMAND testNsga2Binary)

add_executable(testParetoSort test/test_pareto_sort.cpp)
target_link_libraries(testParetoSort OptiLib)
add_test(NAME pareto_sort COMMAND testParetoSort)

add_executable(testOptimize test/test_optimize.cpp)
target_link_libraries(testOptimize OptiLib)
add_test(NAME optimize COMMAND testOptimize)

# Examples of optimize() in examples/. Built with the library; run as tests when BUILD_TESTING is ON.
option(OPTIPP_BUILD_EXAMPLES "Build the examples in examples/" ON)
if (OPTIPP_BUILD_EXAMPLES)
	add_executable(exampleNsga2Zdt1 examples/nsga2_zdt1.cpp)
	target_link_libraries(exampleNsga2Zdt1 OptiLib)
	add_executable(exampleExplorerLatinHypercube examples/explorer_latin_hypercube.cpp)
	target_link_libraries(exampleExplorerLatinHypercube OptiLib)
	if(BUILD_TESTING)
		add_test(NAME example_nsga2_zdt1 COMMAND exampleNsga2Zdt1)
		add_test(NAME example_explorer_latin_hypercube COMMAND exampleExplorerLatinHypercube)
	endif()
endif()

# API reference: Doxygen over include/ and doc/dox/, output in docs/. Not part of the default build.
option(OPTIPP_BUILD_DOCS "Add the optipp_docs target that generates the Doxygen reference" OFF)
if (OPTIPP_BUILD_DOCS)
	find_package(Doxygen REQUIRED)
	# Doxygen resolves the relative paths of Doxyfile from the current directory, so run it from doc/.
	add_custom_target(optipp_docs
		COMMAND Doxygen::doxygen ${CMAKE_SOURCE_DIR}/doc/Doxyfile
		WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}/doc
		COMMENT "Generating the Doxygen reference in docs/"
		VERBATIM)
endif()

# Persistence: JSON, XML and SQLite3 stores of samples, evaluations and Pareto fronts (src/persistence/).
# A separate library, so that OptiLib itself does not depend on TK4CPP::JSON, XML or DB.
if (OPTIPP_WITH_EXTERNAL)
	file(GLOB OptiExternal_src "src/external/*.cpp")
	add_library(OptiExternal STATIC ${OptiExternal_src})
	target_include_directories(OptiExternal PUBLIC "include")
	target_link_libraries(OptiExternal PUBLIC OptiLib TK4CPP::Process TK4CPP::Utility TK4CPP::JSON)
	set_target_properties(OptiExternal PROPERTIES
		ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
		OUTPUT_NAME "OptiExternal")
	if(BUILD_TESTING)
		add_executable(testExternal test/test_external.cpp)
		target_link_libraries(testExternal OptiExternal)
		add_test(NAME external COMMAND testExternal)
	endif()
endif()

# Example of an external program as objective (examples/external_simulator.cpp): the program is also its own simulator.
if (OPTIPP_BUILD_EXAMPLES AND OPTIPP_WITH_EXTERNAL)
	add_executable(exampleExternalSimulator examples/external_simulator.cpp)
	target_link_libraries(exampleExternalSimulator OptiExternal)
	if(BUILD_TESTING)
		add_test(NAME example_external_simulator COMMAND exampleExternalSimulator)
	endif()
endif()

if (OPTIPP_WITH_PROCESSPOOL AND OPTIPP_WITH_EXTERNAL AND BUILD_TESTING)
	add_executable(testProcessPoolExternal test/test_process_pool_external.cpp)
	target_link_libraries(testProcessPoolExternal OptiExternal)
	add_test(NAME process_pool_external COMMAND testProcessPoolExternal)
endif()

if (OPTIPP_WITH_PERSISTENCE)
	file(GLOB OptiPersistence_src "src/persistence/*.cpp")
	add_library(OptiPersistence STATIC ${OptiPersistence_src})
	target_include_directories(OptiPersistence PUBLIC "include")
	target_link_libraries(OptiPersistence PUBLIC OptiLib TK4CPP::JSON TK4CPP::XML TK4CPP::DB)
	set_target_properties(OptiPersistence PROPERTIES
		ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
		OUTPUT_NAME "OptiPersistence")

	if(BUILD_TESTING)
		add_executable(testPersistence test/test_persistence.cpp)
		target_link_libraries(testPersistence OptiPersistence)
		add_test(NAME persistence COMMAND testPersistence)
	endif()
endif()

# External objectives stored in a SQLite session, interrupted and resumed (External.h with Persistence.h, TODO 123).
if (OPTIPP_WITH_EXTERNAL AND OPTIPP_WITH_PERSISTENCE AND BUILD_TESTING)
	add_executable(testExternalPersistence test/test_external_persistence.cpp)
	target_link_libraries(testExternalPersistence OptiExternal OptiPersistence)
	add_test(NAME external_persistence COMMAND testExternalPersistence)
endif()
