#!/bin/bash

# PintOS Lab2 Test Script
# This script runs all Lab2 tests using QEMU

echo "==================================="
echo "PintOS Lab2 Test Suite"
echo "==================================="

# Change to build directory
cd userprog/build

# Test categories
ARGS_TESTS="args-none args-single args-multiple args-many args-dbl-space"
SYSCALL_TESTS="halt exit create-normal create-empty create-null create-bad-ptr create-long create-exists create-bound"
EXEC_TESTS="exec-once exec-arg exec-bad-ptr exec-missing"
WAIT_TESTS="wait-simple wait-twice wait-killed wait-bad-pid"
FILE_TESTS="open-normal open-missing open-boundary open-empty open-null open-bad-ptr open-twice"
READ_TESTS="read-normal read-bad-ptr read-boundary read-zero read-stdout read-bad-fd"
WRITE_TESTS="write-normal write-bad-ptr write-boundary write-zero write-stdin write-bad-fd"
CLOSE_TESTS="close-normal close-stdin close-stdout close-bad-fd close-twice"
ROBUSTNESS_TESTS="bad-read bad-write bad-jump bad-read2 bad-write2 bad-jump2"

# Function to run a single test
run_test() {
    local test_name=$1
    echo -n "Running $test_name... "
    
    # Run the test with timeout
    timeout 10 make tests/userprog/$test_name.result > /dev/null 2>&1
    
    # Check result
    if [ -f tests/userprog/$test_name.result ]; then
        if grep -q "PASS" tests/userprog/$test_name.result; then
            echo "PASS"
            return 0
        else
            echo "FAIL"
            # Show failure details
            echo "  Details:"
            grep -A 5 "FAIL" tests/userprog/$test_name.result | sed 's/^/    /'
            return 1
        fi
    else
        echo "ERROR (no result file)"
        return 1
    fi
}

# Test counters
total=0
passed=0

echo ""
echo "1. Testing Argument Passing:"
echo "----------------------------"
for test in $ARGS_TESTS; do
    run_test $test
    total=$((total + 1))
    [ $? -eq 0 ] && passed=$((passed + 1))
done

echo ""
echo "2. Testing System Calls:"
echo "------------------------"
for test in $SYSCALL_TESTS; do
    if [ -f tests/userprog/$test.ck ]; then
        run_test $test
        total=$((total + 1))
        [ $? -eq 0 ] && passed=$((passed + 1))
    fi
done

echo ""
echo "3. Testing Process Control:"
echo "---------------------------"
for test in $EXEC_TESTS $WAIT_TESTS; do
    if [ -f tests/userprog/$test.ck ]; then
        run_test $test
        total=$((total + 1))
        [ $? -eq 0 ] && passed=$((passed + 1))
    fi
done

echo ""
echo "4. Testing File Operations:"
echo "---------------------------"
for test in $FILE_TESTS $READ_TESTS $WRITE_TESTS $CLOSE_TESTS; do
    if [ -f tests/userprog/$test.ck ]; then
        run_test $test
        total=$((total + 1))
        [ $? -eq 0 ] && passed=$((passed + 1))
    fi
done

echo ""
echo "5. Testing Robustness:"
echo "----------------------"
for test in $ROBUSTNESS_TESTS; do
    if [ -f tests/userprog/$test.ck ]; then
        run_test $test
        total=$((total + 1))
        [ $? -eq 0 ] && passed=$((passed + 1))
    fi
done

echo ""
echo "==================================="
echo "Test Results Summary:"
echo "-----------------------------------"
echo "Total tests run: $total"
echo "Tests passed: $passed"
echo "Tests failed: $((total - passed))"
echo "Success rate: $(( passed * 100 / total ))%"
echo "==================================="

exit $((total - passed))