// Readers for .gdr.json, Silicate 3 (.slc), xdBot compressed (.cml) and the .aml refusal. Used by allReaders() in Formats.cpp.
#pragma once
#include "Formats.hpp"

namespace gdfwr {

const IFormatReader& gdrJsonReader();
const IFormatReader& slc3Reader();
const IFormatReader& cmlReader();
const IFormatReader& amlReader();

}  // namespace gdfwr
