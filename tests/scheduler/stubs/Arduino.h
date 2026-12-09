#pragma once

#include <cstdint>
#include <string>

using String = std::string;

template<typename T>
T constrain(T value, T low, T high) {
    return value < low ? low : value > high ? high : value;
}
