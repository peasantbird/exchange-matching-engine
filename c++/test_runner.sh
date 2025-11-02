#!/bin/bash

# Directory containing the tests
TEST_DIR="tests"

# Loop through all the test files in the directory
for test_file in "$TEST_DIR"/*.in; do
    echo "Running test: $test_file"
    ./grader engine < "$test_file"
done