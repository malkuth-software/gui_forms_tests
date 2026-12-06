// Bundled images are decoded when a theme names them (the first-paint audit,
// 2026-12-05): every program used to decode all twelve images that ship
// with GUI.Forms (37 MB, 125 to 150 ms on the M4) at its first frame, though
// only the candy and gui.material themes draw any. Now
// - no image is named before anything looks one up, and a raster's walk of
//   a registry decodes none of them: one drawn by id draws nothing;
// - find_bundled_image names the image with every variant of its stem, and
//   counts each once (a second lookup counts nothing);
// - a raster that walked the registry before walks it again when an image
//   has been named since, though the registry did not change, and the named
//   images, decoded together on its frame generator's workers, then draw;
// - a second raster with a registry of its own draws them from the same
//   decodes;
// - an image of another stem stays unnamed and undrawn.
// Its own process: the names are the process's, set and never cleared.

#include "gui_forms/resources/image_registry/image_registry.hpp"
#include "gui_forms/resources/types/image_resource_types.hpp"
#include "gui_forms/types/damage_region/damage_region.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "skia_raster.hpp"
#include "src/core/resources/bundled_images/bundled_images.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;
using gui_forms::render::SkiaRaster;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_bundled_image_naming_raster_tests: " << message << '\n';
    std::exit(1);
}

constexpr Size scene_size{64.0, 64.0};

bool contains(const std::vector<ImageId>& ids, ImageId image) {
    const bool found = std::find(ids.begin(), ids.end(), image) != ids.end();
    return found;
}

// Draws `image` over the whole raster, cleared first, and answers whether
// any pixel is no longer transparent.
bool draws_something(SkiaRaster& raster, ImageId image) {
    DamageRegion damage;
    damage.add(Rect{0.0, 0.0, scene_size.width, scene_size.height});
    raster.begin_frame(damage);
    raster.clear_transparent();
    raster.draw_image(image, Rect{0.0, 0.0, scene_size.width, scene_size.height}, 1.0);
    raster.end_frame();
    const std::uint8_t* const bytes = static_cast<const std::uint8_t*>(raster.pixels());
    const std::size_t count = raster.byte_size();
    for (std::size_t at = 3U; at < count; at += 4U) {
        if (bytes[at] != 0U) return true;
    }
    return false;
}

// The variant images of `stem` among every loaded bundled image.
std::vector<ImageId> variants_of(std::string_view stem) {
    const detail::BundledImage* const first = detail::find_bundled_image(stem);
    require(first != nullptr, "the stem ships");
    const std::vector<ImageId> variants = detail::bundled_image_variants((*first).image);
    return variants;
}

}  // namespace

int main() {
    // Nothing has looked an image up yet: none is named.
    require(detail::named_bundled_image_ids().empty(), "no bundled image is named before a lookup");
    require(detail::bundled_images_named() == 0U, "the count starts at none");
    const std::vector<ImageId> shipped = detail::bundled_image_ids();
    require(shipped.size() >= 2U, "images ship");

    SkiaRaster raster;
    require(raster.resize(scene_size, 1.0) || raster.pixel_width() != 0U, "the raster has a surface");
    ImageRegistry registry;
    require(raster.synchronize_images(registry.index()), "an empty registry synchronizes");
    for (const ImageId image : shipped) {
        require(!draws_something(raster, image), "an unnamed bundled image is not decoded, so it draws nothing");
    }

    // Naming the splash names its variants, each counted once.
    const std::vector<ImageId> splash = variants_of("colour-splash");
    require(splash.size() >= 2U, "the splash ships as variants");
    const std::uint64_t named = detail::bundled_images_named();
    require(named == splash.size(), "each variant of the named stem is counted once");
    const std::vector<ImageId> named_ids = detail::named_bundled_image_ids();
    require(named_ids.size() == splash.size(), "only the splash's variants are named");
    for (const ImageId image : splash) require(contains(named_ids, image), "every variant of the stem is named");
    require(detail::find_bundled_image("colour-splash-1") != nullptr, "a variant is found by its own name");
    require(detail::bundled_images_named() == named, "a second lookup counts nothing");

    // The same registry, unchanged: the raster walks it again for the new
    // names, and the splash draws.
    require(raster.synchronize_images(registry.index()), "the registry synchronizes again");
    for (const ImageId image : splash) require(draws_something(raster, image), "a named bundled image draws");
    for (const ImageId image : shipped) {
        if (contains(splash, image)) continue;
        require(!draws_something(raster, image), "an image of another stem stays undecoded");
    }
    // Another raster and registry: the decodes are the process's, shared.
    SkiaRaster second;
    require(second.resize(scene_size, 1.0) || second.pixel_width() != 0U, "the second raster has a surface");
    ImageRegistry other;
    require(second.synchronize_images(other), "another registry synchronizes");
    for (const ImageId image : splash) require(draws_something(second, image), "a second raster draws the splash");
    require(detail::bundled_image_slot(ImageId{1U}) == detail::maximum_bundled_images,
            "an id that is no bundled image has no slot");
    std::cout << "gui_forms_bundled_image_naming_raster_tests: passed\n";
    return 0;
}
