cmake_minimum_required(VERSION 3.10.0)

if (POLICY CMP0048)
  cmake_policy(SET CMP0048 NEW)
endif (POLICY CMP0048)

project(Opti++ VERSION 0.1.0.0)

# Parallel evaluation uses TK4CPP::Thread, which requires C++23 (std::expected).
option(OPTIPP_WITH_THREADPOOL "Evaluate samples in parallel with TK4CPP::Thread" OFF)
if (OPTIPP_WITH_THREADPOOL)
  set(OPTIPP_CXX_STD 23)
else()
  set(OPTIPP_CXX_STD 17)
endif()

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
# Only the Thread module of TK4CPP is built, and only when the thread pool is requested.
if (OPTIPP_WITH_THREADPOOL)
	set(TK4CPP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
	set(TK4CPP_BUILD_DOCS OFF CACHE BOOL "" FORCE)
	foreach(mod UTILITY XML ZIP LOGGING PROCESS JSON CSV JWT CRYPTO ENCODE DB SCHEDULER)
		set(TK4CPP_BUILD_${mod} OFF CACHE BOOL "" FORCE)
	endforeach()
	set(TK4CPP_BUILD_THREAD ON CACHE BOOL "" FORCE)
	add_subdirectory(3rdParty/TK4CPP)
endif()

# Oracle test: NSGA-II-cpp (3rdParty, C++23 with <print>, GCC >= 14 or Clang >= 18 with libc++).
option(OPTIPP_ORACLE_TESTS "Build the NSGA-II-cpp oracle test (needs C++23 <print>)" OFF)

#OPTION(BUILD_TYPE "Build tests." OFF)

#SET(BUILD_TYPE "Static" CACHE STRING "Static")

#SET_PROPERTY(CACHE BUILD_TYPE PROPERTY STRINGS "Static" "Shared" "Both") 

if(MSVC)
	set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /std:c++${OPTIPP_CXX_STD}")
elseif ("${CMAKE_CXX_COMPILER_ID}" STREQUAL "GNU")
	set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -std=gnu++${OPTIPP_CXX_STD}")
	#SET_PROPERTY(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS "Debug" "Release" "RelWithDebInfo" "MinSizeRe") 
	set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall")
endif(MSVC)

file(GLOB AnalysisLib_src "src/*.cpp")
#message( ${AnalysisLib_src} )
#IF(${BUILD_TYPE} MATCHES "Static" OR ${BUILD_TYPE} MATCHES "Both")
	add_library(OptiLib STATIC ${AnalysisLib_src})

if (OPTIPP_WITH_THREADPOOL)
	target_link_libraries(OptiLib PUBLIC TK4CPP::Thread)
	target_compile_definitions(OptiLib PUBLIC OPTIPP_WITH_THREADPOOL)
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
