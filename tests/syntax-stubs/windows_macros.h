// The Geode build on Windows puts <windows.h> in front of EVERY source file (through the precompiled header), and it defines these plain words as macros. A variable or member
// with one of these names compiles everywhere else and breaks that build (v0.5.10-alpha.1: `near` and `far` in analysis/Search). The standard headers come first: they are
// written for the real windows.h, not for these.
#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <variant>
#include <vector>

#define near
#define far
#define IN
#define OUT
#define OPTIONAL
#define CALLBACK
#define interface struct
#define small char
#define hyper long long
#define TRUE 1
#define FALSE 0
#define ERROR 0
#define DELETE 0x00010000L
#define IGNORE 0
#define TRANSPARENT 1
#define OPAQUE 2
#define ABSOLUTE 1
#define RELATIVE 2
#define DIFFERENCE 11
#define PASSTHROUGH 19
