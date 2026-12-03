#include "src/surface/linux/application/linux_host_internal.hpp"
#include "src/core/host/image/host_image_pixels.hpp"
#include "src/core/host/windowing/first_frame_show_testing.hpp"
#include "gui_forms/live_surface.hpp"
#include "gui_forms/basic_controls.hpp"
#include "gui_forms/controls/scrollable_control.hpp"
#include "gui_forms/event/subscription_token/subscription_token.hpp"
#include "gui_forms/timer/timer/timer.hpp"
#include "support/test_watchdog.hpp"
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <fstream>
#include <iostream>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <system_error>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

namespace {
using namespace gui_forms;
using namespace gui_forms::host::linux_detail;
void require(bool condition, const char *message) {
  if (!condition)
    throw std::runtime_error(message);
}
struct Root final : Control {
  explicit Root(StableId id) : Control(std::move(id)) {
    allow_drop = true;
    focusable = true;
  }
  unsigned keys{};
  bool dropped{};
  void on_key_preview(KeyEvent &) override { ++keys; }
  void on_drag(DragEvent &event) override {
    if (event.items.size() != 1)
      return;
    const DragFileListData *files =
        std::get_if<DragFileListData>(&event.items[0]);
    if (files == nullptr ||
        (*files).paths_utf8 !=
            std::vector<std::string>{"/tmp/a b.png", "/tmp/café.png"})
      return;
    event.accepted_effect = DragEffect::copy;
    event.handled = true;
    if (event.action == DragAction::drop)
      dropped = true;
  }
};
// A peer walks windows other clients own (find_shown_window), and one can be
// destroyed between XQueryTree and the next read: a dialog closing as the
// next step's walk starts. Xlib's default handler then exits the peer, and
// the modal dialog it was to answer waits for ever (linux-arm64 CI,
// 2026-11-25: BadWindow on X_GetProperty, then the 45 s ctest timeout). A
// vanished window is only skipped; any other error still fails the peer.
// XGetWindowAttributes reads the window's geometry too, which a vanished
// window answers with BadDrawable: skipped the same way.
// Every peer is a forked child with one thread, so a process-wide handler
// set by the peer is enough.
int peer_x_error(Display *, XErrorEvent *error) {
  if ((*error).error_code == BadWindow || (*error).error_code == BadDrawable)
    return 0;
  std::cerr << "Peer X error " << static_cast<int>((*error).error_code)
            << " on request " << static_cast<int>((*error).request_code)
            << '\n';
  _exit(1);
}
// Whether `window` is mapped and all its ancestors are: shown on the
// screen. A window that vanished reads as not shown.
bool shown(Display *display, ::Window window) {
  XWindowAttributes attributes{};
  const bool read = XGetWindowAttributes(display, window, &attributes) != 0;
  const bool viewable = read && attributes.map_state == IsViewable;
  return viewable;
}
// The first shown window titled `name` in a walk of the tree under `root`
// (parents before children, each level bottom to top), or 0. The walk keeps
// its pending windows in `pending`, not on the call stack: another client's
// tree has no depth this test controls. A window found unmapped is left
// out with its subtree: a dialog's window carries its title from creation,
// before the host has painted its first frame and mapped it, and an
// earlier dialog's window is unmapped before it is destroyed.
::Window find_shown_window(Display *display, ::Window root,
                           const std::string &name) {
  std::vector<::Window> pending{root};
  while (!pending.empty()) {
    const ::Window window = pending.back();
    pending.pop_back();
    if (window != root && !shown(display, window))
      continue;
    char *title = nullptr;
    if (XFetchName(display, window, &title) != 0 && title != nullptr) {
      const bool equal = name == title;
      XFree(title);
      if (equal)
        return window;
    }
    ::Window returned{}, parent{}, *children = nullptr;
    unsigned count{};
    if (XQueryTree(display, window, &returned, &parent, &children, &count) ==
        0)
      continue;
    // Pushed top to bottom, so the bottom child is walked first.
    for (unsigned i = count; i > 0; --i)
      pending.push_back(children[i - 1]);
    if (children != nullptr)
      XFree(children);
  }
  return 0;
}
Display *open_peer_display() {
  static_cast<void>(XSetErrorHandler(&peer_x_error));
  return XOpenDisplay(nullptr);
}
struct Peer final {
  Display *display;
  ::Window window;
  Peer() : display(open_peer_display()), window(0) {
    require(display != nullptr, "Peer cannot connect to X11");
    window = XCreateSimpleWindow(display, DefaultRootWindow(display), 0, 0, 2,
                                 2, 0, 0, 0);
    XSelectInput(display, window, PropertyChangeMask);
  }
  ~Peer() {
    XDestroyWindow(display, window);
    XCloseDisplay(display);
  }
  Atom atom(const char *name) const {
    return XInternAtom(display, name, False);
  }
  // The next event, however long it takes: a peer has no clock of its own
  // (fork_peer). It waits for the test process, and how long that takes
  // depends on the runner's load; a test process that never answers is a
  // hang its watchdog reports, and the peer dies with it.
  XEvent next() {
    XEvent event{};
    XNextEvent(display, &event);
    return event;
  }
  // Selects the creation, mapping, unmapping and destruction of every
  // top-level window (SubstructureNotify on the root), so that
  // wait_shown and wait_gone wake on those events instead of a clock.
  // Called before the first walk: a window mapped after it is reported.
  void watch_top_level_windows() {
    XSelectInput(display, DefaultRootWindow(display), SubstructureNotifyMask);
  }
  // The shown window titled `title`, once there is one: walks the tree
  // again after each event (watch_top_level_windows first). Shown means the
  // host has mapped it, which it does once its first frame is painted
  // (the first-frame show gate) and its run loop is turning: the point at
  // which a person could see the dialog and press a key in it.
  ::Window wait_shown(const char *title) {
    ::Window found = find_shown_window(display, DefaultRootWindow(display), title);
    while (found == 0) {
      static_cast<void>(next());
      found = find_shown_window(display, DefaultRootWindow(display), title);
    }
    return found;
  }
  // Returns once `target` is no longer shown: unmapped or destroyed, which
  // a dialog is when it has taken its answer and closed
  // (watch_top_level_windows first).
  void wait_gone(::Window target) {
    while (shown(display, target))
      static_cast<void>(next());
  }
  std::vector<std::byte> read(const char *target_name) {
    const Atom target = atom(target_name), property = atom("PEER_READ");
    XConvertSelection(display, atom("CLIPBOARD"), target, property, window,
                      CurrentTime);
    XFlush(display);
    bool incremental = false;
    std::vector<std::byte> result;
    for (;;) {
      XEvent event = next();
      if (event.type != SelectionNotify &&
          !(incremental && event.type == PropertyNotify &&
            event.xproperty.state == PropertyNewValue &&
            event.xproperty.atom == property))
        continue;
      if (event.type == SelectionNotify)
        require(event.xselection.property != None, "Clipboard target refused");
      Atom type{};
      int format{};
      unsigned long count{}, left{};
      unsigned char *data = nullptr;
      require(XGetWindowProperty(display, window, property, 0, 20000000, True,
                                 AnyPropertyType, &type, &format, &count, &left,
                                 &data) == Success &&
                  left == 0,
              "Peer property read failed");
      if (type == atom("INCR")) {
        incremental = true;
        XFree(data);
        XFlush(display);
        continue;
      }
      require(type == target && format == 8,
              "Peer received wrong selection type");
      const std::byte *first = reinterpret_cast<const std::byte *>(data);
      if (count != 0)
        result.insert(result.end(), first, first + count);
      XFree(data);
      XFlush(display);
      if (!incremental || count == 0)
        return result;
    }
  }
  void send(::Window target, const char *kind, long one, long two = 0,
            long three = 0, long four = 0) {
    XEvent event{};
    event.xclient.type = ClientMessage;
    event.xclient.display = display;
    event.xclient.window = target;
    event.xclient.message_type = atom(kind);
    event.xclient.format = 32;
    event.xclient.data.l[0] = static_cast<long>(window);
    event.xclient.data.l[1] = one;
    event.xclient.data.l[2] = two;
    event.xclient.data.l[3] = three;
    event.xclient.data.l[4] = four;
    XSendEvent(display, target, False, NoEventMask, &event);
    XFlush(display);
  }
  void key(::Window target, KeySym symbol, unsigned state = 0) {
    XEvent event{};
    event.xkey.type = KeyPress;
    event.xkey.display = display;
    event.xkey.window = target;
    event.xkey.root = DefaultRootWindow(display);
    event.xkey.same_screen = True;
    event.xkey.state = state;
    event.xkey.keycode = XKeysymToKeycode(display, symbol);
    XSendEvent(display, target, False, KeyPressMask, &event);
    event.xkey.type = KeyRelease;
    XSendEvent(display, target, False, KeyReleaseMask, &event);
    XFlush(display);
  }
  // Serve either a direct or ICCCM INCR payload until the receiver completes
  // it.
  void serve(const char *selection, const char *target_name,
             const std::vector<std::byte> &bytes, int ready_fd,
             ::Window inject = 0) {
    XSetSelectionOwner(display, atom(selection), window, CurrentTime);
    XSync(display, False);
    require(XGetSelectionOwner(display, atom(selection)) == window,
            "Peer selection ownership failed");
    const char ready = 'R';
    require(write(ready_fd, &ready, 1) == 1, "Peer ready pipe failed");
    close(ready_fd);
    if (inject != 0)
      key(inject, XK_F2);
    bool transferring = false;
    ::Window receiver = 0;
    Atom property = None;
    std::size_t offset = 0;
    for (;;) {
      XEvent event = next();
      if (event.type == SelectionRequest) {
        const XSelectionRequestEvent request = event.xselectionrequest;
        XEvent response{};
        response.xselection.type = SelectionNotify;
        response.xselection.display = display;
        response.xselection.requestor = request.requestor;
        response.xselection.selection = request.selection;
        response.xselection.target = request.target;
        response.xselection.time = request.time;
        response.xselection.property = None;
        if (request.target == atom(target_name)) {
          receiver = request.requestor;
          property = request.property;
          if (bytes.size() > 64000) {
            XSelectInput(display, receiver, PropertyChangeMask);
            const unsigned long length = bytes.size();
            XChangeProperty(
                display, receiver, property, atom("INCR"), 32, PropModeReplace,
                reinterpret_cast<const unsigned char *>(&length), 1);
            transferring = true;
          } else
            XChangeProperty(
                display, receiver, property, request.target, 8, PropModeReplace,
                reinterpret_cast<const unsigned char *>(bytes.data()),
                static_cast<int>(bytes.size()));
          response.xselection.property = property;
        }
        XSendEvent(display, request.requestor, False, NoEventMask, &response);
        XFlush(display);
        if (response.xselection.property != None && !transferring) {
          XSync(display, False);
          return;
        }
      } else if (transferring && event.type == PropertyNotify &&
                 event.xproperty.window == receiver &&
                 event.xproperty.atom == property &&
                 event.xproperty.state == PropertyDelete) {
        const std::size_t length =
            std::min<std::size_t>(32768, bytes.size() - offset);
        XChangeProperty(
            display, receiver, property, atom(target_name), 8, PropModeReplace,
            reinterpret_cast<const unsigned char *>(bytes.data() + offset),
            static_cast<int>(length));
        offset += length;
        XFlush(display);
        if (length == 0) {
          XSync(display, False);
          return;
        }
      }
    }
  }
};
void child_result(bool pass) { _exit(pass ? 0 : 1); }
// No wait between this process and a peer has a clock of its own: how long
// a peer or this process takes to answer depends on the shared runner's
// load (linux-arm64, run 47161661244: paints at 66 to 117 ms against the
// 50 ms paint budget, and a dialog its peer had keyed waited out a 15 s
// alarm). Every wait is for an event, and what bounds a wait that never
// ends is the test watchdog (tests/support/test_watchdog.hpp), whose
// report names the step in progress (watchdog_phase) and whose limit main
// sets below ctest's TIMEOUT.
//
// Forks a peer process (`failure` is the message if fork fails). The peer
// dies with this process (PR_SET_PDEATHSIG): a test the watchdog ends
// takes its peers with it rather than leaving one blocked on an event,
// holding ctest's output pipe open. Returns the child's id in this process
// and 0 in the child.
pid_t fork_peer(const char *failure) {
  const pid_t parent = getpid();
  const pid_t child = fork();
  require(child >= 0, failure);
  if (child == 0) {
    const bool tied =
        prctl(PR_SET_PDEATHSIG, static_cast<unsigned long>(SIGKILL)) == 0;
    // A parent that ended between fork and prctl sends no signal: its
    // child has been adopted already, and ends here.
    if (!tied || getppid() != parent)
      _exit(1);
  }
  return child;
}
// Turns the run loop until `child` ends, then requires that it passed. The
// loop keeps turning because a peer may need this process's answers to
// finish (a selection's INCR chunks, a drop's XdndStatus).
void wait_child(Runtime &runtime, pid_t child) {
  int status = 0;
  for (;;) {
    const pid_t result = waitpid(child, &status, WNOHANG);
    if (result == child)
      break;
    require(result == 0, "Cannot wait for peer");
    runtime.step(20);
  }
  require(WIFEXITED(status) && WEXITSTATUS(status) == 0,
          "Peer protocol assertion failed");
}
std::vector<std::byte> patterned(std::size_t count) {
  std::vector<std::byte> bytes(count);
  for (std::size_t i = 0; i < count; ++i)
    bytes[i] = static_cast<std::byte>('a' + i % 26);
  return bytes;
}
// With `expected_pixels`, an image read must give exactly those pixels.
void incoming(Runtime &runtime, NativeWindow &window, const char *type,
              const std::vector<std::byte> &bytes, bool image,
              const std::vector<std::byte> *expected_pixels = nullptr) {
  int ready[2];
  require(pipe(ready) == 0, "Cannot create peer pipe");
  test_support::watchdog_phase("linux host: clipboard read from a peer");
  const pid_t child = fork_peer("Cannot fork peer");
  if (child == 0) {
    close(ready[0]);
    try {
      Peer peer;
      peer.serve("CLIPBOARD", type, bytes, ready[1], window.xid);
      child_result(true);
    } catch (const std::exception &error) {
      std::cerr << error.what() << '\n';
      child_result(false);
    }
  }
  close(ready[1]);
  char value{};
  require(read(ready[0], &value, 1) == 1, "Peer never ready");
  close(ready[0]);
  if (image) {
    const HostClipboardImageResult result =
        (*window.services).read_clipboard_image();
    require(result.image() != nullptr && (*result.image()).width == 256 &&
                (*result.image()).height == 256,
            "External PNG clipboard decode failed");
    require(expected_pixels == nullptr ||
                (*result.image()).pixels == *expected_pixels,
            "External clipboard image was not read exactly");
  } else if (std::string_view(type) == "text/uri-list" ||
             std::string_view(type) == "x-special/gnome-copied-files") {
    const HostClipboardFilesResult result = (*window.services).read_clipboard_files();
    require(result.status.accepted() && result.paths_utf8.size() == 1 &&
                result.paths_utf8.front() == "/tmp/Rainstar copied Ω.png",
            "External file clipboard did not decode its local URI");
  } else {
    const HostClipboardTextResult result =
        (*window.services).read_clipboard_text();
    require(result.has_text && result.text_utf8.size() == bytes.size() &&
                std::memcmp(result.text_utf8.data(), bytes.data(),
                            bytes.size()) == 0,
            "External INCR text decode failed");
  }
  wait_child(runtime, child);
}
// The peer presses Return in the dialog once it is shown, then waits for
// it to close (Peer::wait_shown, Peer::wait_gone): events, not sleeps.
void dialog(Runtime &runtime, NativeWindow &window,
            const std::string &directory, bool save) {
  if (save)
    test_support::watchdog_phase("linux host: save dialog a peer answers");
  else
    test_support::watchdog_phase("linux host: open dialog a peer answers");
  const pid_t child = fork_peer("Cannot fork dialog peer");
  if (child == 0) {
    try {
      Peer peer;
      peer.watch_top_level_windows();
      const ::Window target = peer.wait_shown("GUI.Forms service test");
      peer.key(target, XK_Return);
      peer.wait_gone(target);
      child_result(true);
    } catch (const std::exception &error) {
      std::cerr << error.what() << '\n';
      child_result(false);
    }
  }
  HostDialogRequest request;
  request.request_id = save ? 2 : 1;
  if (save) {
    HostSaveFileDialogRequest payload;
    payload.title = "GUI.Forms service test";
    payload.initial_directory = directory;
    payload.suggested_name = "new-picture";
    payload.default_extension = "png";
    payload.confirm_overwrite = true;
    request.payload = payload;
  } else {
    HostOpenFileDialogRequest payload;
    payload.title = "GUI.Forms service test";
    payload.initial_directory = directory;
    payload.suggested_name = "existing.png";
    payload.filters = {{"PNG", {"png"}}};
    request.payload = payload;
  }
  const HostDialogResult result = (*window.services).show_dialog(request);
  const HostPathDialogResult *paths =
      std::get_if<HostPathDialogResult>(&result.payload);
  require(
      paths != nullptr && (*paths).outcome == HostDialogOutcome::accepted &&
          (*paths).paths ==
              std::vector<std::string>{
                  directory + (save ? "/new-picture.png" : "/existing.png")},
      "Retained file dialog returned wrong path");
  wait_child(runtime, child);
}
// One key a peer process sends to the window titled `title` once it shows.
struct PeerKey final {
  const char *title;
  KeySym symbol;
};
// Shows `request` while a peer sends `keys` in order; returns the result.
// Each key goes to its window once that window is shown; a key whose
// window is the one already shown follows the previous key in the same
// event queue, so it is handled after it. After the last key the peer
// waits for that window to close. `phase` names the step for the watchdog.
HostDialogResult dialog_with_keys(Runtime &runtime, NativeWindow &window,
                                  const HostDialogRequest &request,
                                  const std::vector<PeerKey> &keys,
                                  test_support::WatchdogPhase phase) {
  test_support::watchdog_phase(phase);
  const pid_t child = fork_peer("Cannot fork dialog peer");
  if (child == 0) {
    try {
      Peer peer;
      peer.watch_top_level_windows();
      ::Window target = 0;
      for (const PeerKey &step : keys) {
        target = peer.wait_shown(step.title);
        peer.key(target, step.symbol);
      }
      require(target != 0, "A dialog peer needs at least one key");
      peer.wait_gone(target);
      child_result(true);
    } catch (const std::exception &error) {
      std::cerr << error.what() << '\n';
      child_result(false);
    }
  }
  const HostDialogResult result = (*window.services).show_dialog(request);
  wait_child(runtime, child);
  return result;
}
// The portable file dialog settings the X11 dialog applies: CheckFileExists
// off accepts a typed missing file; CheckFileExists on refuses one in a save
// dialog, which stays open until cancelled; CreatePrompt asks before a new
// file is accepted.
void dialog_checks(Runtime &runtime, NativeWindow &window,
                   const std::string &directory) {
  constexpr const char *title = "GUI.Forms service test";
  HostDialogRequest open_request;
  open_request.request_id = 3;
  HostOpenFileDialogRequest open;
  open.title = title;
  open.initial_directory = directory;
  open.suggested_name = "missing.txt";
  open.check_file_exists = false;
  open_request.payload = open;
  HostDialogResult result =
      dialog_with_keys(runtime, window, open_request, {{title, XK_Return}},
                       "linux host: open dialog accepts a missing file");
  const HostPathDialogResult *paths =
      std::get_if<HostPathDialogResult>(&result.payload);
  require(paths != nullptr && (*paths).outcome == HostDialogOutcome::accepted &&
              (*paths).paths ==
                  std::vector<std::string>{directory + "/missing.txt"},
          "CheckFileExists off must accept a typed missing file");

  HostDialogRequest must_exist;
  must_exist.request_id = 5;
  HostSaveFileDialogRequest save;
  save.title = title;
  save.initial_directory = directory;
  save.suggested_name = "absent.txt";
  save.check_file_exists = true;
  must_exist.payload = save;
  result = dialog_with_keys(runtime, window, must_exist,
                            {{title, XK_Return}, {title, XK_Escape}},
                            "linux host: save dialog refuses a missing file");
  paths = std::get_if<HostPathDialogResult>(&result.payload);
  require(paths != nullptr && (*paths).outcome == HostDialogOutcome::cancelled,
          "CheckFileExists on must refuse a missing file and keep the dialog open");

  HostDialogRequest prompt;
  prompt.request_id = 7;
  save.check_file_exists = false;
  save.create_prompt = true;
  save.suggested_name = "created.txt";
  prompt.payload = save;
  result = dialog_with_keys(runtime, window, prompt,
                            {{title, XK_Return}, {"Create file?", XK_Return}},
                            "linux host: save dialog asks to create a file");
  paths = std::get_if<HostPathDialogResult>(&result.payload);
  require(paths != nullptr && (*paths).outcome == HostDialogOutcome::accepted &&
              (*paths).paths ==
                  std::vector<std::string>{directory + "/created.txt"},
          "CreatePrompt must ask, and Yes accept the new file");
}
} // namespace
// The frame sequence (stage DP): an opaque live frame is drawn into the
// raster directly, and an overlay above a changed frame keeps its pixels
// through retained painting of its share.
class SolidControl final : public Control {
public:
  SolidControl(StableId id, const Color color) : Control(std::move(id)), color_(color) {}
  void on_paint(Painter &painter, Rect) override { painter.fill_rect(client_rectangle(), color_); }

private:
  Color color_{};
};
class LiveControl final : public Control {
public:
  LiveControl(StableId id, std::shared_ptr<LiveSurface> surface)
      : Control(std::move(id)), surface_(std::move(surface)) {}
  void on_paint(Painter &painter, Rect) override {
    painter.draw_live_surface(surface_, client_rectangle(), 1.0);
  }

private:
  std::shared_ptr<LiveSurface> surface_;
};
// Fills `area` of a 100 x 80 BGRA frame with `color` and publishes it as
// the frame's damage; the rest of the frame keeps its published pixels.
void publish_color(LiveSurface &surface, const Rect area, const Color color) {
  LiveSurfaceWriteLease write = surface.try_acquire_write(true);
  require(static_cast<bool>(write), "Live write lease refused");
  const std::size_t stride = static_cast<std::size_t>(write.row_bytes());
  std::span<std::byte> pixels = write.pixels();
  for (int y = static_cast<int>(area.y); y < static_cast<int>(area.bottom()); ++y) {
    for (int x = static_cast<int>(area.x); x < static_cast<int>(area.right()); ++x) {
      const std::size_t offset = static_cast<std::size_t>(y) * stride + static_cast<std::size_t>(x) * 4U;
      pixels[offset] = static_cast<std::byte>(color.blue);
      pixels[offset + 1U] = static_cast<std::byte>(color.green);
      pixels[offset + 2U] = static_cast<std::byte>(color.red);
      pixels[offset + 3U] = std::byte{255};
    }
  }
  require(write.publish(area) != 0U, "Live frame not published");
}
// Reads one pixel of the window's raster (premultiplied BGRA8).
Color raster_pixel(const NativeWindow &window, const std::size_t x, const std::size_t y) {
  const unsigned char *row = static_cast<const unsigned char *>(window.raster.pixels()) +
                             y * window.raster.row_bytes();
  return Color::rgba(row[x * 4U + 2U], row[x * 4U + 1U], row[x * 4U], row[x * 4U + 3U]);
}
void live_frame_sequence(Runtime &runtime) {
  const Color red = Color::rgba(255, 0, 0);
  const Color green = Color::rgba(0, 255, 0);
  const Color blue = Color::rgba(0, 0, 255);
  const Color white = Color::rgba(255, 255, 255);
  const Color yellow = Color::rgba(255, 255, 0);
  const std::shared_ptr<LiveSurface> surface = LiveSurface::create(
      {.width = 100U, .height = 80U,
       .pixel_format = LiveSurfacePixelFormat::bgra32_premultiplied_srgb, .opaque = true});
  require(static_cast<bool>(surface), "Live surface not created");
  publish_color(*surface, {0.0, 0.0, 100.0, 80.0}, blue);
  const std::shared_ptr<SolidControl> root = make_control<SolidControl>(StableId("live.root"), red);
  const std::shared_ptr<LiveControl> scene = make_control<LiveControl>(StableId("live.scene"), surface);
  const std::shared_ptr<SolidControl> capsule = make_control<SolidControl>(StableId("live.capsule"), green);
  (*scene).set_requested_bounds({0.0, 0.0, 100.0, 80.0});
  (*capsule).set_requested_bounds({10.0, 10.0, 20.0, 10.0});
  (*capsule).set_paint_plane(PaintPlane::overlay);
  (*root).add_child(scene);
  (*root).add_child(capsule);
  host::LinuxApplicationWindow entry;
  entry.stable_id = "live";
  entry.options.title = "GUI.Forms X11 frame sequence check";
  entry.options.initial_size = {100, 80};
  entry.model = std::make_unique<gui_forms::Window>(root, entry.options.initial_size);
  const std::shared_ptr<NativeWindow> window = runtime.add(std::move(entry));
  (*window).ready();
  gui_forms::Window &model = *(*window).entry.model;
  require(model.queue_live_surface_presentation(scene, surface), "Live surface not registered");
  for (int tick = 0; tick < 8; ++tick) runtime.step(10);
  require((*window).visible, "Frame sequence window is not shown");
  require(raster_pixel(*window, 60U, 60U) == blue && raster_pixel(*window, 15U, 15U) == green,
          "First frame and overlay not composed");
  // Audit E4: with nothing published since, the live clock rests.
  runtime.step(0);
  require((*window).live_idle, "An idle live surface keeps the 16 ms clock running");

  // A change away from the overlay: a live-only tick copies the changed
  // region, widened by one surface pixel on each side (live_damage_in_window),
  // so 7 x 7 for a 5 x 5 change, and paints nothing retained.
  const MetricsSnapshot before = model.metrics_snapshot();
  publish_color(*surface, {50.0, 50.0, 5.0, 5.0}, white);
  runtime.step(0);
  const MetricsSnapshot moved = model.metrics_snapshot();
  require(moved.live_frames_presented == before.live_frames_presented + 1U,
          "Live-only tick did not present one frame");
  require(moved.live_pixels_presented == before.live_pixels_presented + 49U,
          "Live-only tick copied more than the changed region");
  require(moved.paint_passes == before.paint_passes &&
              moved.retained_pixels_presented == before.retained_pixels_presented,
          "Live-only tick painted retained content");
  require(raster_pixel(*window, 52U, 52U) == white && raster_pixel(*window, 60U, 60U) == blue,
          "Changed region not drawn directly");

  // A change beneath the overlay: retained painting repaints the overlay's
  // share over the new frame.
  publish_color(*surface, {5.0, 5.0, 30.0, 10.0}, yellow);
  runtime.step(0);
  const MetricsSnapshot covered = model.metrics_snapshot();
  require(covered.live_frames_presented == moved.live_frames_presented + 1U,
          "Overlay tick did not present one frame");
  require(covered.retained_pixels_presented > moved.retained_pixels_presented,
          "Overlay share was not repainted");
  require(raster_pixel(*window, 6U, 6U) == yellow && raster_pixel(*window, 15U, 12U) == green,
          "Overlay lost its pixels over a changed frame");
  (*window).close(HostCloseReason::application, true);
  runtime.step(0);
}
// Stage DP gate on X11: two distant damaged rectangles paint their sum, not
// their bounding box; the host copies exactly that rectangle set to the
// window; and no pixel outside them changes, in the raster or on the X
// server. The record is notes:results/2026-10-25-dp-gate-x11.
class ColorBlock final : public Control {
public:
  ColorBlock(StableId id, const Color color) : Control(std::move(id)), color_(color) {}
  void on_paint(Painter &painter, Rect) override { painter.fill_rect(client_rectangle(), color_); }
  void set_color(const Color color) {
    color_ = color;
    invalidate(Dirty::paint);
  }

private:
  Color color_{};
};
// Pixels that differ between two copies of a window, counted by whether the
// pixel's centre lies in one of the damaged rectangles.
struct ChangedPixels {
  std::size_t inside{};
  std::size_t outside{};
  // Damaged pixels another client's window hid, so not compared.
  std::size_t hidden_inside{};
};
bool centre_inside(const std::size_t x, const std::size_t y, const std::span<const Rect> rectangles) {
  const Point centre{static_cast<double>(x) + 0.5, static_cast<double>(y) + 0.5};
  for (std::size_t index = 0; index < rectangles.size(); ++index) {
    if (rectangles[index].contains(centre)) return true;
  }
  return false;
}
// `before`, `after` and `hidden` hold `width` x `height` pixels, row by row;
// a pixel whose `hidden` entry is nonzero is not compared (screen_copy).
template <typename Pixel>
ChangedPixels changed_pixels(const std::vector<Pixel> &before, const std::vector<Pixel> &after,
                             const std::vector<unsigned char> &hidden, const std::size_t width,
                             const std::size_t height, const std::span<const Rect> rectangles) {
  require(before.size() == width * height && after.size() == width * height && hidden.size() == width * height,
          "Pixel copies differ in size");
  ChangedPixels changed{};
  for (std::size_t y = 0; y < height; ++y) {
    for (std::size_t x = 0; x < width; ++x) {
      const std::size_t index = y * width + x;
      const bool inside = centre_inside(x, y, rectangles);
      if (hidden[index] != 0U) {
        if (inside) ++changed.hidden_inside;
        continue;
      }
      if (before[index] == after[index]) continue;
      if (inside) {
        ++changed.inside;
      } else {
        ++changed.outside;
      }
    }
  }
  return changed;
}
// The raster's first `width` x `height` pixels, each BGRA pixel in one word.
std::vector<std::uint32_t> raster_copy(const NativeWindow &window, const std::size_t width, const std::size_t height) {
  require(window.raster.pixel_width() >= width && window.raster.pixel_height() >= height,
          "Raster smaller than the window");
  std::vector<std::uint32_t> pixels(width * height);
  const unsigned char *const base = static_cast<const unsigned char *>(window.raster.pixels());
  for (std::size_t y = 0; y < height; ++y) {
    const unsigned char *const row = base + y * window.raster.row_bytes();
    std::memcpy(pixels.data() + y * width, row, width * 4U);
  }
  return pixels;
}
// The X server grabbed by this test's connection while it lives
// (XGrabServer): no other client's request is processed, so no other
// client can map, unmap, restack or draw a window. The host's own requests
// travel on the same connection and still run. CI runs four tests at once
// on one Xvfb display, and every GUI.Forms window opens at (60, 60), so
// another test's window can cover this test's window and leave between two
// screen reads (PR #11, linux-x64: 62800 pixels changed outside the damage
// on the screen, none in the raster). The grab must not span a wait on
// another client.
class ServerGrab final {
public:
  explicit ServerGrab(Display *display) : display_(display) {
    XGrabServer(display_);
    XSync(display_, False);
  }
  ServerGrab(const ServerGrab &) = delete;
  ServerGrab &operator=(const ServerGrab &) = delete;
  ~ServerGrab() {
    XUngrabServer(display_);
    XSync(display_, False);
  }

private:
  Display *display_{};
};
// The window's pixels as the X server holds them, what the screen shows,
// and which of them another top-level window covers (nonzero in `hidden`):
// those show the other window, not this one. Both hold `width` x `height`
// entries, row by row.
struct ScreenCopy {
  std::vector<unsigned long> pixels;
  std::vector<unsigned char> hidden;
};
// Marks in `hidden` the pixels of the window's first `width` x `height`
// that a viewable InputOutput sibling stacked above the window's top-level
// ancestor covers. Read under the caller's grab, so no window is destroyed
// or moved between XQueryTree and the attribute reads.
void mark_hidden_pixels(const NativeWindow &window, const std::size_t width, const std::size_t height,
                        std::vector<unsigned char> &hidden) {
  Display *const display = window.runtime.display;
  ::Window root{};
  ::Window parent{};
  ::Window *children = nullptr;
  unsigned count{};
  // The ancestor that is a child of the root: the window itself without a
  // window manager (Xvfb), else its frame.
  ::Window top = window.xid;
  for (;;) {
    require(XQueryTree(display, top, &root, &parent, &children, &count) != 0, "XQueryTree refused the window");
    if (children != nullptr) XFree(children);
    children = nullptr;
    if (parent == root) break;
    top = parent;
  }
  int origin_x{};
  int origin_y{};
  ::Window child{};
  require(XTranslateCoordinates(display, window.xid, root, 0, 0, &origin_x, &origin_y, &child) != 0,
          "The window is not on the root's screen");
  require(XQueryTree(display, root, &root, &parent, &children, &count) != 0, "XQueryTree refused the root");
  // `children` is in stacking order, bottom first.
  bool above = false;
  for (unsigned index = 0; index < count; ++index) {
    if (children[index] == top) {
      above = true;
      continue;
    }
    if (!above) continue;
    XWindowAttributes attributes{};
    if (XGetWindowAttributes(display, children[index], &attributes) == 0) continue;
    if (attributes.map_state != IsViewable || attributes.c_class != InputOutput) continue;
    // The sibling's outer rectangle in the window's pixels, clipped to it.
    const long left = std::max(0L, static_cast<long>(attributes.x) - origin_x);
    const long top_row = std::max(0L, static_cast<long>(attributes.y) - origin_y);
    const long outer_width = static_cast<long>(attributes.width) + 2L * attributes.border_width;
    const long outer_height = static_cast<long>(attributes.height) + 2L * attributes.border_width;
    const long right = std::min(static_cast<long>(width), static_cast<long>(attributes.x) - origin_x + outer_width);
    const long bottom =
        std::min(static_cast<long>(height), static_cast<long>(attributes.y) - origin_y + outer_height);
    if (left >= right) continue;
    for (long y = top_row; y < bottom; ++y) {
      const std::size_t row = static_cast<std::size_t>(y) * width;
      std::fill(hidden.begin() + static_cast<std::ptrdiff_t>(row + static_cast<std::size_t>(left)),
                hidden.begin() + static_cast<std::ptrdiff_t>(row + static_cast<std::size_t>(right)),
                static_cast<unsigned char>(1U));
    }
  }
  if (children != nullptr) XFree(children);
}
// Reads the screen under `grab`, which the caller holds across every read
// that must agree with another.
ScreenCopy screen_copy(const NativeWindow &window, const ServerGrab &grab, const std::size_t width,
                       const std::size_t height) {
  static_cast<void>(grab);
  Display *const display = window.runtime.display;
  XSync(display, False);
  ScreenCopy copy{};
  copy.hidden.assign(width * height, 0U);
  mark_hidden_pixels(window, width, height, copy.hidden);
  XImage *const image = XGetImage(display, window.xid, 0, 0, static_cast<unsigned>(width),
                                  static_cast<unsigned>(height), AllPlanes, ZPixmap);
  require(image != nullptr, "XGetImage refused the window");
  copy.pixels.resize(width * height);
  for (std::size_t y = 0; y < height; ++y) {
    for (std::size_t x = 0; x < width; ++x) {
      copy.pixels[y * width + x] = XGetPixel(image, static_cast<int>(x), static_cast<int>(y));
    }
  }
  XDestroyImage(image);
  return copy;
}
// One screen read under a grab of its own, for a read compared with the
// raster only.
ScreenCopy screen_copy_alone(const NativeWindow &window, const std::size_t width, const std::size_t height) {
  const ServerGrab grab(window.runtime.display);
  return screen_copy(window, grab, width, height);
}
void damage_rectangles_gate(Runtime &runtime) {
  const Color rest = Color::rgba(90, 90, 90);
  const std::shared_ptr<ColorBlock> root = make_control<ColorBlock>(StableId("dp.root"), Color::rgba(230, 230, 230));
  const std::shared_ptr<ColorBlock> top_left = make_control<ColorBlock>(StableId("dp.top-left"), rest);
  const std::shared_ptr<ColorBlock> bottom_right = make_control<ColorBlock>(StableId("dp.bottom-right"), rest);
  const std::array<Rect, 2> blocks{Rect{10.0, 10.0, 40.0, 30.0}, Rect{340.0, 250.0, 40.0, 30.0}};
  (*top_left).set_requested_bounds(blocks[0]);
  (*bottom_right).set_requested_bounds(blocks[1]);
  (*root).add_child(top_left);
  (*root).add_child(bottom_right);
  host::LinuxApplicationWindow entry;
  entry.stable_id = "dp";
  entry.options.title = "GUI.Forms X11 damage rectangles check";
  entry.options.initial_size = {400, 300};
  entry.model = std::make_unique<gui_forms::Window>(root, entry.options.initial_size);
  const std::shared_ptr<NativeWindow> window = runtime.add(std::move(entry));
  (*window).ready();
  gui_forms::Window &model = *(*window).entry.model;
  for (int tick = 0; tick < 8; ++tick) runtime.step(10);
  require((*window).visible, "Damage rectangles window is not shown");
  // From here to the second screen read no other client runs (ServerGrab):
  // the windows over this one, if any, stay where they are, so a pixel they
  // hide cannot change between the reads, and none can leave and expose
  // this window during the measured frame. The host's own requests still
  // run, and nothing below waits on another client.
  std::optional<ServerGrab> grab{};
  grab.emplace((*window).runtime.display);
  // The X server can still send an expose for the first map after the eight
  // ticks (Xvfb under load: PR #9, painted 66400 of 2400): wait, bounded, until
  // a quiet stretch of ticks paints nothing, so the measured frame holds only
  // the two colour changes.
  double settled = model.metrics_snapshot().painted_damage_area;
  int quiet = 0;
  for (int tick = 0; tick < 200 && quiet < 10; ++tick) {
    runtime.step(10);
    const double now = model.metrics_snapshot().painted_damage_area;
    quiet = now == settled ? quiet + 1 : 0;
    settled = now;
  }
  require(quiet >= 10, "The damage rectangles window kept painting before the change");
  const std::size_t width = 400U;
  const std::size_t height = 300U;
  const std::vector<std::uint32_t> raster_before = raster_copy(*window, width, height);
  const ScreenCopy screen_before = screen_copy(*window, *grab, width, height);

  const MetricsSnapshot before = model.metrics_snapshot();
  (*top_left).set_color(Color::rgba(200, 40, 40));
  (*bottom_right).set_color(Color::rgba(40, 40, 200));
  for (int tick = 0; tick < 4; ++tick) runtime.step(10);
  const MetricsSnapshot after = model.metrics_snapshot();
  const std::vector<std::uint32_t> raster_after = raster_copy(*window, width, height);
  const ScreenCopy screen_after = screen_copy(*window, *grab, width, height);
  grab.reset();

  // The grab kept the covering windows still, so both reads hide the same
  // pixels; their union is taken all the same.
  std::vector<unsigned char> hidden(width * height, 0U);
  for (std::size_t index = 0; index < hidden.size(); ++index) {
    hidden[index] = static_cast<unsigned char>(screen_before.hidden[index] | screen_after.hidden[index]);
  }
  const std::vector<unsigned char> raster_hidden(width * height, 0U);
  const double sum = blocks[0].area() + blocks[1].area();
  const double painted = after.painted_damage_area - before.painted_damage_area;
  const double bounding = after.paint_bounding_area - before.paint_bounding_area;
  const std::uint64_t presents = after.frames_presented - before.frames_presented;
  const std::uint64_t rectangles = after.retained_rectangles_presented - before.retained_rectangles_presented;
  const std::uint64_t pixels = after.retained_pixels_presented - before.retained_pixels_presented;
  const ChangedPixels raster = changed_pixels(raster_before, raster_after, raster_hidden, width, height, blocks);
  const ChangedPixels screen =
      changed_pixels(screen_before.pixels, screen_after.pixels, hidden, width, height, blocks);
  std::cout << "dp-gate|host=x11|sum_area=" << sum << "|painted_area=" << painted << "|bounding_area=" << bounding
            << "|presents=" << presents << "|rectangles_presented=" << rectangles << "|pixels_presented=" << pixels
            << "|raster_changed_inside=" << raster.inside << "|raster_changed_outside=" << raster.outside
            << "|screen_changed_inside=" << screen.inside << "|screen_changed_outside=" << screen.outside
            << "|screen_hidden_inside=" << screen.hidden_inside << '\n';
  require(presents == 1U, "Two distant changes did not present one frame");
  const double difference = painted - sum;
  require(difference < 1.0e-6 && difference > -1.0e-6, "Painted area differs from the rectangles' sum");
  require(bounding > painted * 10.0, "The rectangles are not distant: the test cannot tell a sum from a box");
  require(rectangles == 2U, "The host did not copy the two-rectangle set");
  require(pixels == static_cast<std::uint64_t>(sum), "The host copied more than the two rectangles");
  require(raster.outside == 0U && screen.outside == 0U, "A pixel outside the damaged rectangles changed");
  // A damaged pixel another client's window hides shows that window: every
  // other one must change.
  require(raster.inside == static_cast<std::size_t>(sum) &&
              screen.inside + screen.hidden_inside == static_cast<std::size_t>(sum),
          "The damaged rectangles did not change in the raster and on the screen");
  (*window).close(HostCloseReason::application, true);
  runtime.step(0);
}
// A window of 200 x 120 with a 100 x 80 viewport over a column of twenty
// distinctly coloured stripes (400 tall): the scroll copy gate's scene.
struct ScrollCopyScene final {
  std::shared_ptr<Panel> root;
  std::shared_ptr<ScrollableControl> viewport;
};
ScrollCopyScene scroll_copy_scene() {
  ScrollCopyScene scene{};
  scene.root = make_control<Panel>(StableId("copy.root"));
  // An opaque solid ground whose paint does not depend on its size: the
  // copy's precondition beneath the viewport.
  (*scene.root).set_background(Color::rgba(240, 240, 240));
  scene.viewport = make_control<ScrollableControl>(StableId("copy.viewport"));
  (*scene.viewport).auto_scroll = true;
  (*scene.viewport).set_requested_bounds({10.0, 10.0, 100.0, 80.0});
  const std::shared_ptr<Panel> column = make_control<Panel>(StableId("copy.column"));
  (*column).set_requested_bounds({0.0, 0.0, 80.0, 400.0});
  (*column).set_background(Color::rgba(250, 250, 250));
  for (std::size_t index = 0U; index < 20U; ++index) {
    const std::shared_ptr<Panel> stripe = make_control<Panel>(StableId("copy.stripe." + std::to_string(index)));
    (*stripe).set_requested_bounds({4.0, static_cast<double>(index) * 20.0 + 2.0, 72.0, 16.0});
    (*stripe).set_background(Color::rgba(static_cast<std::uint8_t>(40U + index * 10U),
                                         static_cast<std::uint8_t>(200U - index * 8U),
                                         static_cast<std::uint8_t>((index * 37U) % 256U)));
    (*column).add_child(stripe);
  }
  (*scene.viewport).add_child(column);
  (*scene.root).add_child(scene.viewport);
  return scene;
}
// A fresh whole-window paint of the scene scrolled to `position`.
std::vector<std::uint32_t> scroll_copy_reference(const Point position, const std::size_t width,
                                                 const std::size_t height) {
  const ScrollCopyScene scene = scroll_copy_scene();
  gui_forms::Window window(scene.root, {static_cast<double>(width), static_cast<double>(height)});
  window.perform_layout();
  static_cast<void>((*scene.viewport).scroll_to(position));
  window.perform_layout();
  render::SkiaRaster raster;
  require(raster.resize({static_cast<double>(width), static_cast<double>(height)}, 1.0),
          "Reference raster not allocated");
  require(raster.synchronize_images(window.image_resources()), "Reference images not synchronized");
  raster.begin_frame(DamageRegion{});
  require(window.paint(raster).present(), "Reference did not paint");
  raster.end_frame();
  std::vector<std::uint32_t> pixels(width * height);
  const unsigned char *const base = static_cast<const unsigned char *>(raster.pixels());
  for (std::size_t y = 0; y < height; ++y) {
    std::memcpy(pixels.data() + y * width, base + y * raster.row_bytes(), width * 4U);
  }
  return pixels;
}
// Scroll copies: a scroll that only moves the viewport's children by whole
// pixels moves the raster's pixels and paints only the band it exposed; the
// raster then equals a fresh whole-window paint, and the screen the raster,
// for one scroll per tick and for two scrolls taken in one tick.
void scroll_copy_gate(Runtime &runtime) {
  const ScrollCopyScene scene = scroll_copy_scene();
  host::LinuxApplicationWindow entry;
  entry.stable_id = "copy";
  entry.options.title = "GUI.Forms X11 scroll copy check";
  entry.options.initial_size = {200, 120};
  entry.model = std::make_unique<gui_forms::Window>(scene.root, entry.options.initial_size);
  const std::shared_ptr<NativeWindow> window = runtime.add(std::move(entry));
  (*window).ready();
  gui_forms::Window &model = *(*window).entry.model;
  for (int tick = 0; tick < 8; ++tick) runtime.step(10);
  require((*window).visible, "Scroll copy window is not shown");
#if defined(GUI_FORMS_PREPARED_TEXT)
  require(!model.scroll_copies_supported(), "The prepared raster turned scroll copies on");
#else
  require(model.scroll_copies_supported(), "The Linux raster did not turn scroll copies on");
  const std::size_t width = 200U;
  const std::size_t height = 120U;
  require((*scene.viewport).scroll_by({0.0, 10.0}), "The viewport did not scroll");
  (*window).update();
  require((*window).scroll_copies_applied == 1U, "One scroll did not apply one copy");
  require((*window).damage.empty(), "The copied frame was not presented");
  const std::vector<std::uint32_t> raster_once = raster_copy(*window, width, height);
  require(raster_once == scroll_copy_reference({0.0, 10.0}, width, height),
          "After one scroll the raster differs from a whole-window paint");
  const ScreenCopy screen_once = screen_copy_alone(*window, width, height);
  for (std::size_t index = 0; index < raster_once.size(); ++index) {
    // A pixel another client's window covers shows that window.
    if (screen_once.hidden[index] != 0U) continue;
    require((screen_once.pixels[index] & 0x00ffffffUL) == (raster_once[index] & 0x00ffffffU),
            "After one scroll the screen differs from the raster");
  }

  // Two scrolls taken before one tick draws: the band the first exposed
  // moves with the second copy.
  require((*scene.viewport).scroll_by({0.0, 14.0}), "The viewport did not scroll again");
  // Taken as the window's own update would, without drawing: the damage
  // joins what the window holds (nothing, after a presented tick) and the
  // copy waits for the next tick.
  const DamageRegion first_damage = model.take_damage();
  std::vector<ScrollCopy> first;
  model.take_scroll_copies(first);
  require(first.size() == 1U, "The second scroll did not record a copy");
  for (const Rect rectangle : first_damage.rectangles()) (*window).damage.add(rectangle);
  (*window).pending_copies.push_back(first[0]);
  require((*scene.viewport).scroll_by({0.0, -6.0}), "The viewport did not scroll back");
  (*window).update();
  require((*window).scroll_copies_applied == 3U, "Two scrolls did not apply two copies");
  const std::vector<std::uint32_t> raster_twice = raster_copy(*window, width, height);
  require(raster_twice == scroll_copy_reference({0.0, 18.0}, width, height),
          "After two scrolls the raster differs from a whole-window paint");
  const ScreenCopy screen_twice = screen_copy_alone(*window, width, height);
  for (std::size_t index = 0; index < raster_twice.size(); ++index) {
    // A pixel another client's window covers shows that window.
    if (screen_twice.hidden[index] != 0U) continue;
    require((screen_twice.pixels[index] & 0x00ffffffUL) == (raster_twice[index] & 0x00ffffffU),
            "After two scrolls the screen differs from the raster");
  }
#endif
  (*window).close(HostCloseReason::application, true);
  runtime.step(0);
}
// A directory this test made and removes when it goes, also when a check
// throws.
struct TemporaryDirectory final {
    std::string path;
    explicit TemporaryDirectory(std::string made) : path(std::move(made)) {}
    TemporaryDirectory(const TemporaryDirectory&) = delete;
    TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;
    ~TemporaryDirectory() {
        std::error_code ignored{};
        std::filesystem::remove_all(path, ignored);
    }
};

// A new directory for the dialog checks under the system temporary
// directory, made by mkdtemp. Throws std::runtime_error when it fails.
TemporaryDirectory make_dialog_directory() {
    const std::string pattern = (std::filesystem::temp_directory_path() / "gui-forms-dialog-XXXXXX").string();
    std::vector<char> name(pattern.begin(), pattern.end());
    name.push_back('\0');
    if (mkdtemp(name.data()) == nullptr) throw std::runtime_error("mkdtemp failed for the dialog directory");
    return TemporaryDirectory(std::string(name.data()));
}

struct KeepClientSize final {
  std::function<HostServiceStatus(Size)> *retained{};
  void operator()(std::function<HostServiceStatus(Size)> request) const { *retained = std::move(request); }
};
struct SizeOnWorker final {
  const std::function<HostServiceStatus(Size)> *request{};
  HostServiceStatus *result{};
  void operator()() const { *result = (*request)({300.0, 200.0}); }
};
// A size request reaches the native window, and the model follows only
// through ConfigureNotify, as a user resize does.
void client_size_request(Runtime &runtime) {
  std::function<HostServiceStatus(Size)> request{};
  host::LinuxApplicationWindow entry;
  entry.stable_id = "sized";
  entry.options.title = "GUI.Forms X11 client size check";
  entry.options.initial_size = {320, 240};
  entry.options.minimum_size = {160, 120};
  entry.options.client_size_ready = KeepClientSize{&request};
  entry.model = std::make_unique<gui_forms::Window>(
      make_control<Control>(StableId("sized.root")), entry.options.initial_size);
  const std::shared_ptr<NativeWindow> window = runtime.add(std::move(entry));
  (*window).ready();
  require(static_cast<bool>(request), "Client size request not published");
  gui_forms::Window &model = *(*window).entry.model;
  for (int tick = 0; tick < 4; ++tick) runtime.step(10);
  require(request({100.0, 100.0}).error == HostServiceError::invalid_argument,
          "Size below the window minimum accepted");
  HostServiceStatus worker{};
  std::thread thread(SizeOnWorker{&request, &worker});
  thread.join();
  require(worker.error == HostServiceError::wrong_thread, "Foreign-thread size request accepted");
  require(request({300.0, 200.0}).accepted(), "Client size request refused");
  require(model.client_size() == Size{320.0, 240.0}, "Model resized before the native window");
  for (int tick = 0; tick < 50 && model.client_size() != Size{300.0, 200.0}; ++tick) runtime.step(10);
  require(model.client_size() == Size{300.0, 200.0}, "Native resize did not reach the model");
  (*window).close(HostCloseReason::application, true);
  runtime.step(0);
  require(request({300.0, 200.0}).error == HostServiceError::after_shutdown,
          "Size request outlived the window");
}
// One native image layout for present_kernels: a visual's masks, its depth,
// and the window's alpha mask and grant.
struct PresentLayout final {
  unsigned long red_mask;
  unsigned long green_mask;
  unsigned long blue_mask;
  int depth;
  unsigned long alpha_mask;
  bool present_alpha;
  NativePresentKernel kernel;
};

// SK2: the present copies the raster's BGRA8 rows as they are for the common
// visual, and the fallback kernels give the same colours for other layouts.
// The images are client-side, so every layout is checked whatever the
// server's own visual.
// The first-frame show gate on X11 (first_frame_show.hpp): a shown window
// stays unmapped until the model's first frame is painted into the raster,
// is mapped by that frame, and its first Expose copies the raster without
// painting again. A window closed or hidden before its show is never
// mapped; a zero ceiling maps at once.
class CountingBlock final : public Control {
public:
  CountingBlock(StableId id, const Color color) : Control(std::move(id)), color_(color) {}
  void on_paint(Painter &painter, Rect) override {
    ++paints;
    painter.fill_rect(client_rectangle(), color_);
  }
  unsigned paints{};

private:
  Color color_{};
};
std::shared_ptr<NativeWindow> first_show_window(Runtime &runtime, const std::shared_ptr<CountingBlock> &root,
                                                const char *stable_id, std::chrono::milliseconds ceiling) {
  host::LinuxApplicationWindow entry;
  entry.stable_id = stable_id;
  entry.options.title = "GUI.Forms X11 first-frame show check";
  entry.options.initial_size = {160, 100};
  entry.options.print_metrics_on_close = false;
  entry.options.first_frame_show_ceiling = ceiling;
  entry.model = std::make_unique<gui_forms::Window>(root, entry.options.initial_size);
  const std::shared_ptr<NativeWindow> window = runtime.add(std::move(entry));
  return window;
}
void first_frame_show_gate(Runtime &runtime) {
  const std::size_t width = 160U;
  const std::size_t height = 100U;
  {
    const std::shared_ptr<CountingBlock> root =
        make_control<CountingBlock>(StableId("first.root"), Color::rgba(30, 95, 180));
    const std::shared_ptr<NativeWindow> window =
        first_show_window(runtime, root, "first", std::chrono::milliseconds(300));
    require(!(*window).visible && !(*window).shown_once, "A gated window was mapped before its first frame");
    require((*window).first_show.waiting(), "The show request did not start the wait");
    (*window).ready();
    // One turn paints the model into the raster and maps the window.
    runtime.step(0);
    require((*root).paints >= 1U, "The first frame was not painted while unmapped");
    require((*window).visible && (*window).shown_once, "The painted first frame did not map the window");
    require((*window).first_show.snapshot().last_cause == FirstFrameShowCause::frame_presented,
            "The show was not released by the frame");
    const unsigned painted = (*root).paints;
    const std::vector<std::uint32_t> raster = raster_copy(*window, width, height);
    // The Expose burst: copied from the raster, nothing painted again.
    for (int tick = 0; tick < 8 && (*window).first_show_copy_pending; ++tick) runtime.step(10);
    require(!(*window).first_show_copy_pending, "The first Expose burst never arrived");
    require((*root).paints == painted, "The first Expose painted again instead of copying the raster");
    const ScreenCopy screen = screen_copy_alone(*window, width, height);
    const std::size_t centre = (height / 2U) * width + width / 2U;
    const std::vector<std::uint32_t> raster_after = raster_copy(*window, width, height);
    require(raster_after[centre] == raster[centre], "The raster changed across the first Expose");
    // A centre another client's window covers shows that window.
    require(screen.hidden[centre] != 0U || (screen.pixels[centre] & 0xFFFFFFU) == (raster[centre] & 0xFFFFFFU),
            "The window does not show the first frame's pixels");
    (*window).close(HostCloseReason::application, true);
    runtime.step(0);
  }
  {
    const std::shared_ptr<CountingBlock> root =
        make_control<CountingBlock>(StableId("closed.root"), Color::rgba(200, 40, 40));
    const std::shared_ptr<NativeWindow> window =
        first_show_window(runtime, root, "closed", std::chrono::milliseconds(300));
    (*window).close(HostCloseReason::application, true);
    for (int tick = 0; tick < 3; ++tick) runtime.step(10);
    require(!(*window).shown_once, "A window closed before its show was mapped");
    require((*window).first_show.snapshot().cancelled_waits == 1U, "The close did not cancel the wait");
  }
  {
    const std::shared_ptr<CountingBlock> root =
        make_control<CountingBlock>(StableId("hidden.root"), Color::rgba(40, 160, 60));
    const std::shared_ptr<NativeWindow> window =
        first_show_window(runtime, root, "hidden", std::chrono::milliseconds(300));
    (*window).action(ActionKind::hide);
    for (int tick = 0; tick < 3; ++tick) runtime.step(10);
    require(!(*window).shown_once, "A window hidden before its show was mapped");
    require((*window).first_show.state() == FirstFrameShowState::idle, "The hide did not end the wait");
    (*window).action(ActionKind::show);
    runtime.step(0);
    require((*window).visible, "A show after the hide did not map the window");
    (*window).close(HostCloseReason::application, true);
    runtime.step(0);
  }
  {
    // The first frame is the first complete frame staged, whatever damage
    // is pending after it: a window that animates (new damage after every
    // present) is mapped on its first frame, not at the ceiling.
    const std::shared_ptr<CountingBlock> root =
        make_control<CountingBlock>(StableId("animating.root"), Color::rgba(200, 60, 40));
    const std::shared_ptr<NativeWindow> window =
        first_show_window(runtime, root, "animating", std::chrono::milliseconds(300));
    (*window).ready();
    (*window).update();
    (*window).first_show_staging = false;
    require((*root).paints >= 1U, "The animating window's first frame was not painted");
    // The next animation frame's damage is pending before the gate is asked.
    (*window).damage.add({0.0, 0.0, 40.0, 20.0});
    (*window).advance_first_show(std::chrono::steady_clock::now());
    require((*window).visible && (*window).shown_once, "An animating window waited past its first frame");
    require((*window).first_show.snapshot().last_cause == FirstFrameShowCause::frame_presented,
            "An animating window was not released by its first frame");
    require((*window).first_show.snapshot().slow_first_frames == 0U, "An animating window counted as slow");
    (*window).close(HostCloseReason::application, true);
    runtime.step(0);
  }
  {
    const std::shared_ptr<CountingBlock> root =
        make_control<CountingBlock>(StableId("zero.root"), Color::rgba(90, 90, 90));
    // The host's show-at-once path, through the test-only hook: no
    // program option turns the gate off (a zero ceiling waits 300 ms).
    const std::shared_ptr<NativeWindow> window =
        first_show_window(runtime, root, "zero", std::chrono::milliseconds(0));
    require(!(*window).shown_once && (*window).first_show.waiting(), "A zero ceiling turned the gate off");
    (*window).action(ActionKind::hide);
    gui_forms::detail::FirstFrameShowGateTesting::show_at_once((*window).first_show);
    (*window).action(ActionKind::show);
    require((*window).visible && (*window).shown_once, "The show-at-once hook did not map at once");
    require((*window).first_show.snapshot().last_cause == FirstFrameShowCause::immediate,
            "The show-at-once hook's show was not immediate");
    (*window).close(HostCloseReason::application, true);
    runtime.step(0);
  }
}
void present_kernels(Display *display) {
  // Three premultiplied BGRA8 pixels: red 200, green 100, blue 50 at alpha
  // 255; red 255, green 0, blue 0 at alpha 255; red 64, green 32, blue 16 at
  // alpha 128.
  const std::array<unsigned char, 12> source{50, 100, 200, 255, 0, 0, 255, 255, 16, 32, 64, 128};
  const NativePresentSource bgra{source.data(), source.size(), 0UL, false};
  const std::array<PresentLayout, 6> layouts{{
      {0xff0000UL, 0xff00UL, 0xffUL, 24, 0UL, false, NativePresentKernel::plain_copy},
      {0xff0000UL, 0xff00UL, 0xffUL, 32, 0xff000000UL, true, NativePresentKernel::plain_copy},
      {0xff0000UL, 0xff00UL, 0xffUL, 32, 0xff000000UL, false, NativePresentKernel::byte_channels},
      {0xffUL, 0xff00UL, 0xff0000UL, 24, 0UL, false, NativePresentKernel::byte_channels},
      {0x3ff00000UL, 0xffc00UL, 0x3ffUL, 30, 0UL, false, NativePresentKernel::scaled32},
      {0xf800UL, 0x7e0UL, 0x1fUL, 16, 0UL, false, NativePresentKernel::generic},
  }};
  for (const PresentLayout &layout : layouts) {
    Visual visual{};
    visual.c_class = TrueColor;
    visual.red_mask = layout.red_mask;
    visual.green_mask = layout.green_mask;
    visual.blue_mask = layout.blue_mask;
    visual.bits_per_rgb = 8;
    XImage *const image = XCreateImage(display, &visual, static_cast<unsigned>(layout.depth), ZPixmap, 0,
                                       nullptr, 3, 1, 32, 0);
    require(image != nullptr, "Cannot make a present image");
    std::vector<char> data(static_cast<std::size_t>((*image).bytes_per_line), 0);
    (*image).data = data.data();
    NativePresentSource present = bgra;
    present.alpha_mask = layout.alpha_mask;
    present.present_alpha = layout.present_alpha;
    const std::optional<NativePresentKernel> kernel = convert_present_rectangle(*image, present, 0, 0, 3, 1);
    require(kernel == layout.kernel, "The present chose the wrong kernel");
    for (int column = 0; column < 3; ++column) {
      const unsigned char *const pixel = source.data() + static_cast<std::size_t>(column) * 4U;
      const unsigned long value = XGetPixel(image, column, 0);
      const std::array<unsigned long, 3> masks{layout.red_mask, layout.green_mask, layout.blue_mask};
      const std::array<unsigned, 3> channels{pixel[2], pixel[1], pixel[0]};
      for (std::size_t channel = 0; channel < masks.size(); ++channel) {
        const unsigned shift = static_cast<unsigned>(std::countr_zero(masks[channel]));
        const unsigned long maximum = masks[channel] >> shift;
        const unsigned long expected = (channels[channel] * maximum + 127U) / 255U;
        require(((value & masks[channel]) >> shift) == expected, "A present changed a colour channel");
      }
      if (layout.alpha_mask != 0) {
        const unsigned long alpha = (value & layout.alpha_mask) >> 24U;
        require(alpha == (layout.present_alpha ? pixel[3] : 255U), "A present changed alpha");
      }
    }
    (*image).data = nullptr;
    XDestroyImage(image);
  }
}

// The XDND source's pure parts (linux_drag_drop.cpp): file URIs that the
// destination side (local_files) reads back unchanged, and the effect a
// drag asks for under each modifier. A real drag needs a held button the
// pointer grab follows, so the drop itself is a hand check (the integration
// queue entry for host-drag-and-drop).
void xdnd_source_helpers() {
  require(xdnd_file_uri("/tmp/a b/\xCE\xA9%.txt") == "file:///tmp/a%20b/%CE%A9%25.txt",
          "a file URI percent-encodes every byte outside the unreserved set and '/'");
  DragFileListData files;
  files.paths_utf8 = {"/captures/a.iq", "/tmp/a b/\xCE\xA9%.txt"};
  const std::vector<std::byte> list = xdnd_uri_list(files);
  const std::string text(reinterpret_cast<const char *>(list.data()), list.size());
  require(text == "file:///captures/a.iq\r\nfile:///tmp/a%20b/%CE%A9%25.txt\r\n",
          "text/uri-list holds one URI a line, each ended by CR LF");
  const DragFileListData read = local_files(list);
  require(read.paths_utf8 == files.paths_utf8, "the destination reads the source's paths back unchanged");
  const DragEffect all = DragEffect::copy | DragEffect::move | DragEffect::link;
  require(xdnd_requested_effect(0U, all) == DragEffect::copy, "no modifier asks for a copy");
  require(xdnd_requested_effect(ShiftMask, all) == DragEffect::move, "Shift asks for a move");
  require(xdnd_requested_effect(ControlMask, all) == DragEffect::copy, "Control asks for a copy");
  require(xdnd_requested_effect(ShiftMask | ControlMask, all) == DragEffect::link,
          "Shift and Control ask for a link");
  require(xdnd_requested_effect(ShiftMask, DragEffect::copy) == DragEffect::copy,
          "an effect not allowed falls back to the first allowed");
  require(xdnd_requested_effect(0U, DragEffect::move | DragEffect::link) == DragEffect::move,
          "without copy the first allowed is a move");
}

// Counts a timer's ticks.
struct CountTicks final {
  // The test's counter (observing).
  int &ticks;
  void operator()() const { ++ticks; }
};

// Timers run under a drag (audit: a Linux drag froze animations, the FAULT
// lamp, caret blink and drag-hover auto-scroll): the drag loop's turn,
// xdnd_drag_turn, fires a window's due timer without the run loop, its wait
// is the timer's deadline, and the wait for XdndFinished bounds it.
void timer_fires_during_drag(Runtime &runtime) {
  const std::shared_ptr<Control> root = make_control<Control>(StableId("drag.timer.root"));
  host::LinuxApplicationWindow entry;
  entry.stable_id = "drag.timer";
  entry.options.title = "GUI.Forms drag timer check";
  entry.options.initial_size = {80, 60};
  entry.model = std::make_unique<gui_forms::Window>(root, entry.options.initial_size);
  const std::shared_ptr<NativeWindow> window = runtime.add(std::move(entry));
  (*window).ready();
  for (int tick = 0; tick < 8; ++tick)
    runtime.step(10);
  int ticks = 0;
  Timer timer(*(*window).entry.model, std::chrono::milliseconds(200));
  const SubscriptionToken subscription = timer.tick().subscribe(CountTicks{ticks});
  timer.start_at(std::chrono::steady_clock::now() + std::chrono::milliseconds(40));
  const int first_wait = xdnd_drag_turn(runtime, -1);
  require(first_wait >= 0 && first_wait <= 41, "a drag turn waits for the timer's deadline");
  require(xdnd_drag_turn(runtime, 5) <= 5, "the wait for XdndFinished bounds a drag turn's wait");
  // Until the tick, however long the runner takes: a timer that never
  // fires is a hang the watchdog reports under this phase.
  test_support::watchdog_phase("linux host: timer fires during a drag");
  while (ticks == 0) {
    const int wait = xdnd_drag_turn(runtime, 100);
    if (ticks == 0 && wait > 0)
      runtime.wait_for_work(wait);
  }
  require(ticks == 1, "a timer fires during a drag");
  timer.stop();
  (*window).close(HostCloseReason::application, true);
  runtime.step(0);
}

// Closes its window from the timer's tick: the hostile handler.
struct CloseOnTick final {
  // The window under test (observing).
  NativeWindow &window;
  // The test's counter (observing).
  int &ticks;
  void operator()() const {
    ++ticks;
    window.close(HostCloseReason::application, true);
  }
};

// Hostile handlers under a drag (house style section 5): a timer that
// fires during a drag from the program closes the drag's source window.
// The drag must end cancelled, give up XdndSelection, and keep the window
// (whose services ran the drag) alive until the run loop's turn ends; the
// sanitizer tree reports any use of freed state. The drag runs from a
// simulated held button (run_xdnd_drag_from), since no button is down here.
void drag_survives_source_close(Runtime &runtime) {
  const std::shared_ptr<Control> root = make_control<Control>(StableId("drag.close.root"));
  host::LinuxApplicationWindow entry;
  entry.stable_id = "drag.close";
  entry.options.title = "GUI.Forms drag source close check";
  entry.options.initial_size = {80, 60};
  entry.model = std::make_unique<gui_forms::Window>(root, entry.options.initial_size);
  std::shared_ptr<NativeWindow> window = runtime.add(std::move(entry));
  (*window).ready();
  for (int tick = 0; tick < 8; ++tick)
    runtime.step(10);
  require((*window).visible, "the drag source window is shown");
  const ::Window xid = (*window).xid;
  int ticks = 0;
  {
    Timer timer(*(*window).entry.model, std::chrono::milliseconds(200));
    const SubscriptionToken subscription = timer.tick().subscribe(CloseOnTick{*window, ticks});
    timer.start_at(std::chrono::steady_clock::now() + std::chrono::milliseconds(30));
    const HostDragSourceRequest request{{DragTextData{"dragged"}}, DragEffect::copy};
    const XdndDragOutcome outcome =
        run_xdnd_drag_from(*window, request, XdndDragStart{Button1Mask, 10, 10, Button1Mask});
    require(outcome.status.accepted(), "a simulated drag starts");
    require(ticks == 1 && (*window).closed, "the timer fired during the drag and closed its window");
    require(outcome.performed_effect == DragEffect::none, "a drag whose source closed ends cancelled");
    require(XGetSelectionOwner(runtime.display, runtime.atom("XdndSelection")) != xid &&
                runtime.drag_offer_owner == 0,
            "a cancelled drag gives up XdndSelection and its offer");
  }
  const std::weak_ptr<NativeWindow> watched = window;
  window.reset();
  require(!watched.expired() && runtime.drag_held_windows.size() == 1U,
          "the drag holds its source window to the end of the run loop's turn");
  runtime.reclaim();
  require(runtime.drag_held_windows.empty(), "the turn's end releases the drag's hold");
  runtime.step(0);
}

int main() {
  // The watchdog bounds every wait in this program (fork_peer). Its ceiling
  // is 60 s times the tree's slowdown; ctest ends this program at 45 s
  // times the same slowdown (cmake/sections/main.cmake), without a report.
  // Two thirds of the ceiling (40 s in the normal suite) ends a hang first,
  // with the step it was in. A passing run takes about 2 s.
  const std::chrono::milliseconds limit =
      test_support::tree_test_watchdog_ceiling() * 2 / 3;
  static_cast<void>(test_support::lower_test_watchdog_limit(limit));
  try {
    require(host::linux_capabilities().supports(HostCapability::accessibility),
            "the Linux host advertises accessibility");
    // XDND both ways.
    require(host::linux_capabilities().supports(HostCapability::typed_drag_destination) &&
                host::linux_capabilities().supports(HostCapability::typed_drag_source),
            "the Linux host reports drops and drags to other programs");
    xdnd_source_helpers();
    Runtime runtime;
    present_kernels(runtime.display);
    const std::shared_ptr<Root> root =
        make_control<Root>(StableId("linux.services"));
    host::LinuxApplicationWindow entry;
    entry.stable_id = "services";
    entry.options.title = "GUI.Forms Linux protocol check";
    entry.options.initial_size = {640, 480};
    entry.model =
        std::make_unique<gui_forms::Window>(root, entry.options.initial_size);
    const std::shared_ptr<NativeWindow> window = runtime.add(std::move(entry));
    (*window).ready();
    require((*(*window).entry.model).request_focus(root), "Cannot focus probe");
    runtime.step(0);
    const std::vector<std::byte> large = patterned(180000);
    require((*(*window).services)
                .write_clipboard_text(std::string_view(
                    reinterpret_cast<const char *>(large.data()), large.size()))
                .accepted(),
            "Cannot own text clipboard");
    test_support::watchdog_phase("linux host: clipboard text a peer reads");
    pid_t child = fork_peer("Cannot fork outgoing peer");
    if (child == 0) {
      try {
        Peer peer;
        require(peer.read("UTF8_STRING") == large,
                "Outgoing INCR text mismatch");
        child_result(true);
      } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        child_result(false);
      }
    }
    wait_child(runtime, child);
    incoming(runtime, *window, "UTF8_STRING", large, false);
    HostImage image;
    image.width = 256;
    image.height = 256;
    image.row_bytes = 1024;
    image.pixels.resize(256 * 256 * 4);
    // Random valid premultiplied BGRA8: each colour channel at most alpha.
    std::uint32_t random = 91;
    for (std::size_t i = 0; i < image.pixels.size(); i += 4U) {
      random = random * 1664525U + 1013904223U;
      const unsigned alpha = random >> 24U;
      for (std::size_t channel = 0; channel < 3U; ++channel) {
        random = random * 1664525U + 1013904223U;
        image.pixels[i + channel] =
            static_cast<std::byte>((random >> 16U) % (alpha + 1U));
      }
      image.pixels[i + 3U] = static_cast<std::byte>(alpha);
    }
    require(
        (*(*window).services).write_clipboard_image(image.view()).accepted(),
        "Cannot own image clipboard");
    const HostClipboardImageResult owned =
        (*(*window).services).read_clipboard_image();
    require(owned.image() != nullptr && (*owned.image()).pixels == image.pixels,
            "Owned clipboard image did not round-trip exactly");
    const std::vector<std::byte> png = runtime.clipboard_png;
    require(png.size() > 65536, "PNG workload does not cover INCR");
    test_support::watchdog_phase("linux host: clipboard image a peer reads");
    child = fork_peer("Cannot fork image peer");
    if (child == 0) {
      try {
        Peer peer;
        require(peer.read("image/png") == png, "Outgoing INCR PNG mismatch");
        child_result(true);
      } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        child_result(false);
      }
    }
    wait_child(runtime, child);
    // A valid premultiplied image survives PNG's straight alpha exactly.
    incoming(runtime, *window, "image/png", png, true, &image.pixels);
    // A version-1 private image (straight RGBA8) from an older GUI.Forms
    // peer is read through the input kernel into the same pixels.
    std::vector<std::byte> version_one(16U + image.pixels.size());
    const std::array<unsigned char, 16> header{'G', 'F', 'I', 'M', 1, 0, 0, 0,
                                               0, 1, 0, 0, 0, 1, 0, 0};
    for (std::size_t i = 0; i < header.size(); ++i)
      version_one[i] = static_cast<std::byte>(header[i]);
    for (std::size_t i = 0; i < image.pixels.size(); i += 4U) {
      const std::uint8_t alpha = std::to_integer<std::uint8_t>(image.pixels[i + 3U]);
      for (std::size_t channel = 0; channel < 3U; ++channel) {
        const std::uint8_t premultiplied =
            std::to_integer<std::uint8_t>(image.pixels[i + 2U - channel]);
        version_one[16U + i + channel] =
            std::byte{detail::straight_channel(premultiplied, alpha)};
      }
      version_one[16U + i + 3U] = std::byte{alpha};
    }
    incoming(runtime, *window, "application/x-gui-forms-rgba", version_one, true,
             &image.pixels);
    const std::string file_uri = "file:///tmp/Rainstar%20copied%20%CE%A9.png\r\n";
    const std::span<const std::byte> uri_bytes = std::as_bytes(std::span(file_uri));
    incoming(runtime, *window, "text/uri-list",
             std::vector<std::byte>(uri_bytes.begin(), uri_bytes.end()), false);
    const std::string gnome_uri = "copy\n" + file_uri;
    const std::span<const std::byte> gnome_bytes = std::as_bytes(std::span(gnome_uri));
    incoming(runtime, *window, "x-special/gnome-copied-files",
             std::vector<std::byte>(gnome_bytes.begin(), gnome_bytes.end()), false);
    runtime.step(0);
    require((*root).keys >= 2, "Selection wait discarded keyboard input");
    test_support::watchdog_phase("linux host: file drop from a peer");
    child = fork_peer("Cannot fork drop peer");
    if (child == 0) {
      try {
        Peer peer;
        XSetSelectionOwner(peer.display, peer.atom("XdndSelection"),
                           peer.window, CurrentTime);
        peer.send((*window).xid, "XdndEnter", 5L << 24,
                  peer.atom("text/uri-list"));
        int x{}, y{};
        ::Window unused{};
        XTranslateCoordinates(peer.display, (*window).xid,
                              DefaultRootWindow(peer.display), 50, 50, &x, &y,
                              &unused);
        peer.send((*window).xid, "XdndPosition", 0,
                  (static_cast<long>(x) << 16) | (y & 65535), CurrentTime,
                  peer.atom("XdndActionCopy"));
        bool done = false;
        while (!done) {
          XEvent event = peer.next();
          if (event.type == SelectionRequest) {
            const std::string uri =
                "# "
                "comment\r\nfile:///tmp/a%20b.png\r\nfile://localhost/tmp/"
                "caf%C3%A9.png\r\nfile://remote/tmp/not-local.png\r\n";
            XChangeProperty(peer.display, event.xselectionrequest.requestor,
                            event.xselectionrequest.property,
                            peer.atom("text/uri-list"), 8, PropModeReplace,
                            reinterpret_cast<const unsigned char *>(uri.data()),
                            static_cast<int>(uri.size()));
            XEvent response{};
            response.xselection.type = SelectionNotify;
            response.xselection.display = peer.display;
            response.xselection.requestor = event.xselectionrequest.requestor;
            response.xselection.selection = event.xselectionrequest.selection;
            response.xselection.target = event.xselectionrequest.target;
            response.xselection.property = event.xselectionrequest.property;
            response.xselection.time = event.xselectionrequest.time;
            XSendEvent(peer.display, response.xselection.requestor, False,
                       NoEventMask, &response);
            XFlush(peer.display);
          } else if (event.type == ClientMessage &&
                     event.xclient.message_type == peer.atom("XdndStatus")) {
            require((event.xclient.data.l[1] & 1) != 0,
                    "Drop target rejected valid local files");
            peer.send((*window).xid, "XdndDrop", 0, CurrentTime);
          } else if (event.type == ClientMessage &&
                     event.xclient.message_type == peer.atom("XdndFinished")) {
            require((event.xclient.data.l[1] & 1) != 0,
                    "Drop completion rejected");
            done = true;
          }
        }
        child_result(true);
      } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        child_result(false);
      }
    }
    wait_child(runtime, child);
    require((*root).dropped, "Native drop did not reach retained control");
    // A directory mkdtemp made (mode 0700, a new name), not a predictable
    // /tmp name another user or an earlier run could have left a link or a
    // directory at; removed on every way out (B-gf-tests-07-F4).
    const TemporaryDirectory made = make_dialog_directory();
    const std::string& directory = made.path;
    std::ofstream(directory + "/existing.png").put('x');
    dialog(runtime, *window, directory, false);
    dialog(runtime, *window, directory, true);
    dialog_checks(runtime, *window, directory);
    test_support::watchdog_phase("linux host: live frame sequence");
    live_frame_sequence(runtime);
    test_support::watchdog_phase("linux host: damage rectangles gate");
    damage_rectangles_gate(runtime);
    test_support::watchdog_phase("linux host: scroll copy gate");
    scroll_copy_gate(runtime);
    test_support::watchdog_phase("linux host: client size request");
    client_size_request(runtime);
    test_support::watchdog_phase("linux host: first-frame show gate");
    first_frame_show_gate(runtime);
    timer_fires_during_drag(runtime);
    test_support::watchdog_phase("linux host: drag survives source close");
    drag_survives_source_close(runtime);
    (*window).close(HostCloseReason::application, true);
    std::cout << "X11 services: cross-process text and PNG INCR, preserved "
                 "input, local file drops, open/save dialogs, live frame sequence, client size request, first-frame show passed\n";
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
