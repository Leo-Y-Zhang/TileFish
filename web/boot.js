// The page's first script, run before it is drawn (web/index.html loads it in <head>; the
// page's Content-Security-Policy allows no inline script).
(function () {
  // The theme chosen under Advanced, at once, so the page never flashes the other one.
  try { var t = localStorage.getItem("tilefish.theme"); if (t === "light" || t === "dark") document.documentElement.dataset.theme = t; } catch (e) { /* no storage */ }

  // Several cores for the engine: coi-sw.js makes the page cross-origin isolated (GitHub Pages
  // cannot send the headers). On the first visit the page reloads once, before any game, to
  // come under it; where it cannot, the engine simply runs on one core.
  if (!self.crossOriginIsolated && "serviceWorker" in navigator && self.isSecureContext) {
    navigator.serviceWorker.register("coi-sw.js").then(function (r) {
      function ready() {
        if (self.crossOriginIsolated) return;
        try { if (typeof G !== "undefined" && G) return; if (sessionStorage.getItem("tilefish.coi")) return; sessionStorage.setItem("tilefish.coi", "1"); } catch (e) { return; }
        location.reload();
      }
      var w = r.installing || r.waiting;
      if (r.active && !w) ready(); else if (w) w.addEventListener("statechange", function () { if (w.state === "activated") ready(); });
    }).catch(function () {});
  }
})();
