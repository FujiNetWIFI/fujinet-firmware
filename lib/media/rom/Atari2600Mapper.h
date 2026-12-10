#ifndef ATARI2600MAPPER_H
#define ATARI2600MAPPER_H

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

// The board a plain 2600 image was made for, read off its code as MAME's identify_cart_type()
// and detect_super_chip() read it, by the name Stella and a .cfg give it. Nothing for a size
// MAME can only guess at. A FujiNet hybrid is named by its tag: F6FN, F6SCFN, F4FN or F4SCFN.
std::optional<std::string_view> atari2600Mapper(std::span<const uint8_t> image);

#endif /* ATARI2600MAPPER_H */
