## TinySurf

![TinySurf logo](img/tinysurf.png)

This is a lightweight browser written in C that uses GTK4. It's a fork of NetSurf.

### Building

cmake -B build && cmake --build build

Subsequent builds can use `cmake --build build` directly. Keep the build
directory to reuse compiled objects and unchanged generated JavaScript
bindings, including across CMake reconfiguration.

### Address bar

Bare words such as `acid3` and phrases search with the selected search engine
(DuckDuckGo by default). Domains, IP addresses and `localhost` without a scheme
use HTTPS. Explicit schemes such as `http://` are
preserved. If DNS cannot resolve a typed HTTP(S) hostname, TinySurf tries it
once with `www.` prepended. HTTP errors and other connection failures do not
trigger this retry.

### Screenshots

To capture the browser window after ten seconds and quit, pass an image path
and optionally a URL or local file:

```
tinysurf --screenshotquit screenshot.png http://acid3.acidtests.org/
```

PNG (`.png`) and JPEG (`.jpg` or `.jpeg`) are supported. Without a URL,
TinySurf opens its configured homepage. The command exits with a nonzero status
if the screenshot cannot be saved or the window is closed before capture.

### General info

* Version: 1.1.18
* License: MIT and GPL2, see the `LICENSE` file for more information.
