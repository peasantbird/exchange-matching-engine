#!/bin/bash

for i in {1..5}
do
    ./grader engine < tests/custom_test_4.in > tests/custom_test_4.out
done