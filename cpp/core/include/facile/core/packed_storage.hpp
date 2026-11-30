#pragma once

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace facile::core {

// Palette indices packed into padded 64-bit words (values never span longs), ported from Horizon's storage.rs PackedStorage.
class PackedStorage {
public:
  PackedStorage(std::uint8_t bits, std::size_t len) : bits_(bits), len_(len), per_word_(per_word(bits)), mask_(mask(bits)) {
    words_.assign(word_count(), 0);
  }

  static PackedStorage create(std::uint8_t bits, std::size_t len) { return PackedStorage(bits, len); }

  static PackedStorage from_words(std::uint8_t bits, std::size_t len, std::vector<std::uint64_t> words) {
    PackedStorage s(bits, len);
    const std::size_t expected = s.word_count();
    if (words.size() != expected) {
      throw std::invalid_argument("PackedStorage::from_words invalid length");
    }
    s.words_ = std::move(words);
    return s;
  }

  [[nodiscard]] std::uint8_t bits() const { return bits_; }
  [[nodiscard]] std::size_t len() const { return len_; }
  [[nodiscard]] bool is_empty() const { return len_ == 0; }
  [[nodiscard]] const std::vector<std::uint64_t>& words() const { return words_; }

  [[nodiscard]] std::uint32_t get(std::size_t index) const {
    const auto [word, shift] = location(index);
    return static_cast<std::uint32_t>((words_[word] >> shift) & mask_);
  }

  // Unbounds-checked read; caller guarantees index < len.
  [[nodiscard]] std::uint32_t read(std::size_t index) const {
    const auto [word, shift] = slot(index);
    return static_cast<std::uint32_t>((words_[word] >> shift) & mask_);
  }

  // Unbounds-checked write; returns previous value.
  std::uint32_t write(std::size_t index, std::uint32_t value) {
    const auto [word, shift] = slot(index);
    const std::uint32_t old = static_cast<std::uint32_t>((words_[word] >> shift) & mask_);
    words_[word] = (words_[word] & ~(mask_ << shift)) | (static_cast<std::uint64_t>(value) << shift);
    return old;
  }

  // Checked set; returns previous value. Rejects out-of-range and too-large values before mutation.
  std::uint32_t set(std::size_t index, std::uint32_t value) {
    const auto [word, shift] = location(index);
    if (static_cast<std::uint64_t>(value) > mask_ || value > 0x7FFFFFFFu) {
      throw std::invalid_argument("PackedStorage::set value too large");
    }
    const std::uint32_t old = static_cast<std::uint32_t>((words_[word] >> shift) & mask_);
    words_[word] = (words_[word] & ~(mask_ << shift)) | (static_cast<std::uint64_t>(value) << shift);
    return old;
  }

  void fill(std::uint32_t value) {
    if (static_cast<std::uint64_t>(value) > mask_ || value > 0x7FFFFFFFu) {
      throw std::invalid_argument("PackedStorage::fill value too large");
    }
    std::uint64_t word = value;
    std::uint32_t shift = bits_;
    while (shift < 64) { word |= word << shift; shift *= 2; }
    std::fill(words_.begin(), words_.end(), word);
  }

  [[nodiscard]] std::vector<std::uint32_t> unpack() const {
    std::vector<std::uint32_t> values;
    values.reserve(len_);
    unpack_into(values);
    return values;
  }

  void unpack_into(std::vector<std::uint32_t>& out) const {
    out.clear();
    out.reserve(len_);
    for (std::uint64_t word : words_) {
      const std::size_t slots = std::min(per_word_, len_ - out.size());
      for (std::size_t slot = 0; slot < slots; ++slot) {
        out.push_back(static_cast<std::uint32_t>((word >> (slot * bits_)) & mask_));
      }
    }
  }

private:
  [[nodiscard]] static std::size_t per_word(std::uint8_t bits) {
    if (bits < 1 || bits > 32) throw std::invalid_argument("PackedStorage invalid bits");
    return 64 / bits;
  }
  [[nodiscard]] static std::uint64_t mask(std::uint8_t bits) { return (1ULL << bits) - 1ULL; }

  [[nodiscard]] std::size_t word_count() const { return (len_ + per_word_ - 1) / per_word_; }

  [[nodiscard]] std::pair<std::size_t, std::uint32_t> slot(std::size_t index) const {
    return {index / per_word_, static_cast<std::uint32_t>((index % per_word_) * bits_)};
  }

  [[nodiscard]] std::pair<std::size_t, std::uint32_t> location(std::size_t index) const {
    if (index >= len_) throw std::out_of_range("PackedStorage index out of range");
    return slot(index);
  }

  std::uint8_t bits_;
  std::size_t len_;
  std::size_t per_word_;
  std::uint64_t mask_;
  std::vector<std::uint64_t> words_;
};

// Mth.ceillog2
[[nodiscard]] inline std::uint8_t ceil_log2(std::size_t n) {
  if (n <= 1) return 0;
  std::uint8_t bits = 0;
  --n;
  while (n != 0) { ++bits; n >>= 1; }
  return bits;
}

// Words of bits-wide values: ceil(entries / (64/bits))
[[nodiscard]] inline std::size_t storage_len(std::uint8_t bits, std::size_t entries) {
  if (bits == 0) return 0;
  const std::size_t per_word = 64 / bits;
  return (entries + per_word - 1) / per_word;
}

} // namespace facile::core
