#pragma once

#include "facile/core/jmath.hpp"
#include "facile/core/position.hpp"
#include "facile/core/terrain_density.hpp"
#include "facile/core/worldgen.hpp"
#include "facile/core/xoroshiro.hpp"
#include "facile/world/chunk.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

namespace facile::world {

// Placeholder numeric IDs until the full 26.3 block-state registry is ported.
// Keep them stable: generated chunks, meshes and parity fixtures all refer to them.
inline constexpr BlockStateId kAirState = 0;
inline constexpr BlockStateId kStoneState = 1;
inline constexpr BlockStateId kDirtState = 2;
inline constexpr BlockStateId kGrassState = 3;

struct SurfaceVertex {
  float x = 0.0F;
  float y = 0.0F;
  float z = 0.0F;
  float r = 0.0F;
  float g = 0.0F;
  float b = 0.0F;
};

struct ChunkMesh {
  std::vector<SurfaceVertex> vertices;
  [[nodiscard]] std::size_t vertex_count() const { return vertices.size(); }
};

struct ChunkSummary {
  std::int32_t min_height = 0;
  std::int32_t max_height = 0;
  double average_height = 0.0;
  std::uint64_t hash = 0;
};

namespace detail {

// The compiled blended-noise density oscillates around zero. A descending Y
// term turns it into a solid-below/air-above column for the surface search;
// the scale keeps the surface near vanilla's sea level without pretending to
// be the full vanilla density graph.
class TerrainColumnDensity final : public facile::core::terrain::Sampler {
public:
  using Value = facile::core::terrain::Sampler::Value;

  explicit TerrainColumnDensity(facile::core::terrain::SamplerPtr base) : base_(std::move(base)) {}

  [[nodiscard]] Value sample_value(facile::core::terrain::SamplerContext& context,
                                   facile::core::terrain::Volume::Coordinates p) const override {
    const Value base = base_->sample_value(context, p);
    if (std::holds_alternative<facile::core::terrain::SampleError>(base)) {
      return std::get<facile::core::terrain::SampleError>(base);
    }
    const float noise = std::get<float>(base) * 4096.0F;
    const float depth = (64.0F - static_cast<float>(p[1])) * 0.125F;
    return noise + depth;
  }

private:
  facile::core::terrain::SamplerPtr base_;
};

} // namespace detail

// Deterministic overworld generator driven by the ported vanilla blended
// noise and surface-search density samplers. All workers hold value copies of
// its immutable shared samplers, so generation is chunk-independent without
// any hidden per-thread state.
class OverworldGenerator {
public:
  static constexpr int kLatticeSpacing = 8;
  static constexpr int kMinHeight = 56;
  static constexpr int kMaxHeight = 84;

  explicit OverworldGenerator(std::int64_t seed)
      : positional_(facile::core::XoroshiroRandom(seed).fork_positional()) {
    // matches tools/fixtures/datapacks/horizon_worldgen_test/.../base_3d_noise.json
    facile::core::XoroshiroRandom stream =
        facile::core::XoroshiroRandom(seed).fork_positional().from_hash_of("minecraft:terrain");
    const facile::core::terrain::BlendedNoise blended{0.25, 0.125, 40.0, 120.0, 8.0};
    const auto compiled = blended.compile(stream);
    if (!std::holds_alternative<facile::core::terrain::SamplerPtr>(compiled)) {
      throw std::runtime_error("failed to compile Facile blended terrain noise");
    }
    const auto density = std::make_shared<detail::TerrainColumnDensity>(
        std::get<facile::core::terrain::SamplerPtr>(compiled));
    const auto upper = std::make_shared<facile::core::terrain::ConstantSampler>(128.0F);
    const auto search = facile::core::terrain::compile_surface_search(density, upper, -64, 8);
    if (!std::holds_alternative<facile::core::terrain::SamplerPtr>(search)) {
      throw std::runtime_error("failed to compile Facile surface search");
    }
    surface_ = std::get<facile::core::terrain::SamplerPtr>(search);
  }

  [[nodiscard]] std::int32_t lattice_height(std::int32_t x, std::int32_t z) const {
    auto random = positional_.at(facile::core::BlockPos{x, 0, z});
    return kMinHeight + random.next_int_bound(kMaxHeight - kMinHeight + 1);
  }

  [[nodiscard]] double height_at(double x, double z) const {
    const double lx = std::floor(x / static_cast<double>(kLatticeSpacing));
    const double lz = std::floor(z / static_cast<double>(kLatticeSpacing));
    const double fx = x / static_cast<double>(kLatticeSpacing) - lx;
    const double fz = z / static_cast<double>(kLatticeSpacing) - lz;
    const double sx = fx * fx * (3.0 - 2.0 * fx);
    const double sz = fz * fz * (3.0 - 2.0 * fz);

    const auto ax = static_cast<std::int32_t>(lx);
    const auto az = static_cast<std::int32_t>(lz);
    const double h00 = static_cast<double>(lattice_height(ax, az));
    const double h10 = static_cast<double>(lattice_height(ax + 1, az));
    const double h01 = static_cast<double>(lattice_height(ax, az + 1));
    const double h11 = static_cast<double>(lattice_height(ax + 1, az + 1));
    const double bottom = facile::core::jmath::lerp(h00, h10, sx);
    const double top = facile::core::jmath::lerp(h01, h11, sx);
    return facile::core::jmath::lerp(bottom, top, sz);
  }

  [[nodiscard]] std::int32_t column_height(std::int32_t x, std::int32_t z) const {
    facile::core::terrain::SamplerContext context;
    const auto value = surface_->sample_value(context, {x, 0, z});
    if (std::holds_alternative<facile::core::terrain::SampleError>(value))
      return -64;
    const float height = std::get<float>(value);
    return static_cast<std::int32_t>(std::floor(static_cast<double>(height)));
  }

  [[nodiscard]] Chunk generate_chunk(facile::core::ChunkPos pos) const {
    Chunk chunk(pos);
    for (std::int32_t z = 0; z < 16; ++z) {
      for (std::int32_t x = 0; x < 16; ++x) {
        const std::int32_t wx = pos.x * 16 + x;
        const std::int32_t wz = pos.z * 16 + z;
        const std::int32_t height = column_height(wx, wz);
        for (std::int32_t y = -64; y <= height; ++y) {
          const BlockStateId state = y == height       ? kGrassState
                                     : y >= height - 3 ? kDirtState
                                                       : kStoneState;
          chunk.set_block(facile::core::BlockPos{wx, y, wz}, state);
        }
      }
    }
    return chunk;
  }

  [[nodiscard]] ChunkSummary summarize(facile::core::ChunkPos pos) const {
    ChunkSummary summary;
    summary.min_height = 128;
    std::uint64_t height_hash = 14695981039346656037ULL;
    double total = 0.0;
    for (std::int32_t z = 0; z < 16; ++z) {
      for (std::int32_t x = 0; x < 16; ++x) {
        const std::int32_t height = column_height(pos.x * 16 + x, pos.z * 16 + z);
        summary.min_height = std::min(summary.min_height, height);
        summary.max_height = std::max(summary.max_height, height);
        total += static_cast<double>(height);
        height_hash ^= static_cast<std::uint64_t>(static_cast<std::uint32_t>(height));
        height_hash *= 1099511628211ULL;
      }
    }
    summary.average_height = total / 256.0;
    summary.hash = height_hash;
    return summary;
  }

  // Top surface quads plus side faces where a neighbouring column is lower.
  [[nodiscard]] ChunkMesh build_surface_mesh(facile::core::ChunkPos pos) const {
    ChunkMesh mesh;
    mesh.vertices.reserve(256U * 6U);
    for (std::int32_t z = 0; z < 16; ++z) {
      for (std::int32_t x = 0; x < 16; ++x) {
        const std::int32_t wx = pos.x * 16 + x;
        const std::int32_t wz = pos.z * 16 + z;
        const std::int32_t height = column_height(wx, wz);
        const auto color = block_color(kGrassState);
        const float x0 = static_cast<float>(wx);
        const float x1 = x0 + 1.0F;
        const float z0 = static_cast<float>(wz);
        const float z1 = z0 + 1.0F;
        const float y = static_cast<float>(height + 1);

        append_quad(mesh, {x0, y, z0}, {x1, y, z0}, {x1, y, z1}, {x0, y, z1}, color);

        const std::array<std::pair<std::int32_t, std::int32_t>, 4> neighbours{{
            {wx - 1, wz},
            {wx + 1, wz},
            {wx, wz - 1},
            {wx, wz + 1},
        }};
        for (const auto& [nx, nz] : neighbours) {
          const std::int32_t neighbour_height = column_height(nx, nz);
          if (neighbour_height >= height)
            continue;
          const float bottom = static_cast<float>(neighbour_height + 1);
          if (nx < wx) {
            append_quad(mesh, {x0, bottom, z0}, {x0, y, z0}, {x0, y, z1}, {x0, bottom, z1},
                        block_color(kDirtState));
          } else if (nx > wx) {
            append_quad(mesh, {x1, bottom, z1}, {x1, y, z1}, {x1, y, z0}, {x1, bottom, z0},
                        block_color(kDirtState));
          } else if (nz < wz) {
            append_quad(mesh, {x1, bottom, z0}, {x1, y, z0}, {x0, y, z0}, {x0, bottom, z0},
                        block_color(kDirtState));
          } else {
            append_quad(mesh, {x0, bottom, z1}, {x0, y, z1}, {x1, y, z1}, {x1, bottom, z1},
                        block_color(kDirtState));
          }
        }
      }
    }
    return mesh;
  }

  [[nodiscard]] static std::array<float, 3> block_color(BlockStateId state) {
    switch (state) {
    case kGrassState:
      return {0.24F, 0.58F, 0.22F};
    case kDirtState:
      return {0.45F, 0.30F, 0.18F};
    default:
      return {0.42F, 0.44F, 0.48F};
    }
  }

private:
  using Point = std::array<float, 3>;
  using Color = std::array<float, 3>;

  static void append_quad(ChunkMesh& mesh, const Point& a, const Point& b, const Point& c,
                          const Point& d, const Color& color) {
    const std::array<Point, 6> triangles{{a, b, c, a, c, d}};
    for (const Point& p : triangles) {
      mesh.vertices.push_back(SurfaceVertex{p[0], p[1], p[2], color[0], color[1], color[2]});
    }
  }

  facile::core::XoroshiroPositionalRandom positional_;
  facile::core::terrain::SamplerPtr surface_;
};

} // namespace facile::world
