#!/bin/bash

for i in {1..10}
do
    ./grader_arm64-apple-darwin engine < tests/custom_test_6.in > tests/custom_test_6.out
done