#include "follow_cases.h"

#include <iostream>

int main() {
    for (const auto& item : chordlab::follow_cases::followCases()) {
        std::cout << chordlab::follow_cases::formatFollowCase(item, item.rows());
    }
    return std::cout ? 0 : 1;
}
