// A patch that gives files the name under which a run always asked for them. Nothing is renamed here.
#pragma once
#include <string>

#include "report.hpp"

// Marks in the report which files are in the patch and why others are not. Returns the patch, or nothing.
std::string renamePatch(Report& report, const Disk& disk, const Recorder& recorder);
