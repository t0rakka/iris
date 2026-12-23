# Iris - Lightweight Vulkan UI library

A C++20 static library for Vulkan user interfaces, built on Mango.
Iris provides a linear FP16 canvas, text, controls and image atlas drawing.
Applications own layout, input, fonts and other assets.

## Build and install

Install Mango with Vulkan support first. Use CMake 3.21 or newer and Ninja.
From the Iris root on macOS or Linux, run

```sh
cmake --preset default
cd build
ninja
sudo ninja install
```

For a user-local install, replace the last command with
`cmake --install . --prefix "$HOME/.local"`. Configure consumers with
`-DCMAKE_PREFIX_PATH="$HOME/.local"` if that prefix is outside their search path.

### Windows with vcpkg

Open a Visual Studio Developer PowerShell. Use the same architecture and
vcpkg dependencies as your installed Mango. Set `VCPKG_ROOT` to the folder
containing vcpkg. The preset selects its toolchain and uses classic mode.

```powershell
$env:VCPKG_ROOT = "C:\src\vcpkg"
cmake --preset vcpkg
cmake --build --preset vcpkg
cmake --install build-vcpkg
```

The vcpkg preset installs into `$VCPKG_ROOT/installed/<triplet>`, next to
Mango. Consumers that use the vcpkg toolchain find Iris on that search path.
The default preset uses Ninja on Windows too. Each preset has its own
build directory so they never share a cached compiler or toolchain.

## Use from CMake

```cmake
find_package(iris 0.1 CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE iris::iris)
```

The target brings in Mango and C++20. Reinstall after library changes and
relink applications that use the static library.

Include `<iris/widgets.hpp>` for controls or `<iris/canvas.hpp>` for drawing alone. The library accepts borrowed Vulkan handles and a Mango allocator through `iris::Device`. Keep them alive until the UI and all submitted draws have finished.

Create one `Widgets` per output with a font path and optional icon paths. Call `begin` with the command buffer, output extent, a valid sampled scene image, an optional second image, content scale, HDR flag and pointer coordinates in framebuffer pixels. Use `px` to scale logical dimensions. Draw controls and call `end` with the same command buffer and extent plus the swapchain frame index to get the composed target.

The application owns layout, values and events. Use `Rect::contains` to route presses. Inside a numeric field, `numberStep` returns -1 or +1 for the end buttons and zero for the drag region. Keep project-specific actions, assets and engine adapters in the application.

### Vertical scrollbars

Keep an `iris::Scrollbar` for each scrollable region. Each frame, give Iris
a track rectangle in framebuffer pixels. The offset, visible extent and
maximum offset can all be in rows, logical units or pixels.

```cpp
iris::Scrollbar bar;
double offset = 0;

// In the draw pass, after the content.
ui.scrollbar(bar, track, offset, visibleRows, std::max(0, totalRows - visibleRows));

// In the pointer handler, before dispatching to other controls.
if (bar.input(event, x, y))
{
    offset = bar.offset;
    requestRedraw();
    return;
}
```

Forward `iris::Scrollbar::Event::Press` and `Release` for the left button
and `Move` for pointer motion. Keep forwarding events outside the track
during a drag. Iris handles the grab point, track clicks, clamping, hover
colors and release. In an event-driven viewer, request a redraw when
`bar.hot(x, y)` changes. Reset the bar with `bar = {};` when leaving the
screen. The normalized `place`, `press`, `drag` and `release` API also
remains available.

`Canvas::draw` takes linear RGB and opacity in the fourth color component.
Use 0 for transparent and 1 for opaque. Iris blends in linear light.
For example, `ui.canvas.draw(panel, {0, 0, 0, 0.84f});` darkens the area
behind a label. Draw the background first and the text last.

Use `Canvas::atlas` to fit a source rectangle from the secondary sampled image
into a destination rectangle. The sampler clamps to texel centers within
the slot. `<iris/rect.hpp>` provides geometry without Vulkan dependencies.
