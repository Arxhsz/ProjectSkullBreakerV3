/* Skull Breaker V3 field manual — shared chrome.
   Each page sets <body data-page="slug">; this injects the favicon, the top bar
   and the grouped sidebar navigation, marks the current page, wires the mobile
   menu toggle, and builds an "on this page" rail from the <h2> headings. */
(function () {
  "use strict";

  var REPO = "https://github.com/Arxhsz/ProjectSkullBreakerV3";

  var NAV = [
    { title: "START", links: [
      ["index.html", "Overview"],
      ["interface.html", "Interface & controls"],
      ["hardware.html", "Hardware & wiring"],
    ]},
    { title: "MODULES", links: [
      ["wifi.html", "Wi-Fi"],
      ["bluetooth.html", "Bluetooth LE"],
      ["ghz24.html", "2.4 GHz / NRF24"],
      ["tools.html", "Tools"],
      ["files.html", "Files & storage"],
    ]},
    { title: "SYSTEM", links: [
      ["diagnostics.html", "Diagnostics & battery"],
      ["flash.html", "Build & flash"],
      ["releases.html", "Releases"],
      ["troubleshooting.html", "Troubleshooting"],
    ]},
  ];

  var page = document.body.getAttribute("data-page") || "index.html";
  if (page.indexOf(".html") === -1) page += ".html";

  // ---- Favicon ----
  var icon = document.createElement("link");
  icon.rel = "icon";
  icon.type = "image/png";
  icon.href = "favicon-v3.png";
  document.head.appendChild(icon);

  // ---- Search index (loaded once, used by the sidebar search box) ----
  if (!window.SB_SEARCH) {
    var sd = document.createElement("script");
    sd.src = "assets/search-data.js";
    document.head.appendChild(sd);
  }

  // ---- Top bar ----
  var topbar = document.createElement("header");
  topbar.className = "topbar";
  topbar.innerHTML =
    '<a class="brand" href="index.html">' +
    '<img src="skull-white.png" alt="" width="42" height="42">' +
    '<span>SKULL BREAKER<small>V3 / FIELD MANUAL</small></span></a>' +
    '<div class="top-actions">' +
    '<a href="' + REPO + '">GitHub \u2197</a>' +
    '<a href="flash.html">Install</a>' +
    '<button class="menu-toggle" aria-controls="sidebar" aria-expanded="false">Menu</button>' +
    '</div>';

  // ---- Sidebar ----
  var sidebar = document.createElement("nav");
  sidebar.id = "sidebar";
  sidebar.className = "sidebar";
  sidebar.setAttribute("aria-label", "Field manual");
  var html =
    '<div class="search-box">' +
    '<label class="eyebrow" for="msearch">Search</label>' +
    '<input id="msearch" type="search" placeholder="Find an app or topic" autocomplete="off" spellcheck="false">' +
    '<div class="search-results" hidden></div>' +
    '</div>';
  NAV.forEach(function (group) {
    html += '<div class="group"><h2>' + group.title + "</h2>";
    group.links.forEach(function (l) {
      var cur = l[0] === page ? ' aria-current="page"' : "";
      html += '<a href="' + l[0] + '"' + cur + ">" + l[1] + "</a>";
    });
    html += "</div>";
  });
  sidebar.innerHTML = html;

  // The page body holds only <main>; wrap it in the three-column shell.
  var main = document.querySelector("main");
  main.classList.add("main"); // the stylesheet targets .main for padding + width

  // Wrap wide tables so they scroll on narrow screens instead of crushing text.
  main.querySelectorAll("table").forEach(function (tb) {
    if (tb.parentElement && tb.parentElement.classList.contains("table-scroll")) return;
    var wrap = document.createElement("div");
    wrap.className = "table-scroll";
    tb.parentNode.insertBefore(wrap, tb);
    wrap.appendChild(tb);
  });
  var shell = document.createElement("div");
  shell.className = "shell";
  document.body.insertBefore(topbar, document.body.firstChild);
  document.body.insertBefore(shell, main);
  shell.appendChild(sidebar);
  shell.appendChild(main);

  // ---- "On this page" rail, built from section <h2>s ----
  var heads = main.querySelectorAll("section.section > h2, .pagehead h1");
  var items = [];
  main.querySelectorAll("section.section > h2").forEach(function (h) {
    if (!h.id) {
      h.id = h.textContent.toLowerCase().replace(/[^a-z0-9]+/g, "-").replace(/(^-|-$)/g, "").slice(0, 48) || ("s" + items.length);
    }
    items.push(h);
  });
  if (items.length > 1) {
    var toc = document.createElement("aside");
    toc.className = "toc";
    toc.setAttribute("aria-label", "On this page");
    var t = '<div class="eyebrow">On this page</div>';
    items.forEach(function (h) {
      t += '<a href="#' + h.id + '">' + h.textContent.replace(/^\/\/\s*/, "") + "</a>";
    });
    toc.innerHTML = t;
    shell.appendChild(toc);

    // scroll-spy
    var links = {};
    toc.querySelectorAll("a").forEach(function (a) { links[a.getAttribute("href").slice(1)] = a; });
    if ("IntersectionObserver" in window) {
      var current = null;
      var io = new IntersectionObserver(function (entries) {
        entries.forEach(function (e) {
          if (e.isIntersecting) {
            if (current) current.classList.remove("current");
            current = links[e.target.id];
            if (current) current.classList.add("current");
          }
        });
      }, { rootMargin: "-80px 0px -70% 0px" });
      items.forEach(function (h) { io.observe(h); });
    }
  }

  // ---- Mobile menu ----
  var toggle = topbar.querySelector(".menu-toggle");
  toggle.addEventListener("click", function () {
    var open = sidebar.classList.toggle("open");
    toggle.setAttribute("aria-expanded", open ? "true" : "false");
  });
  sidebar.addEventListener("click", function (e) {
    if (e.target.tagName === "A") sidebar.classList.remove("open");
  });

  // ---- Sidebar search ----
  var si = sidebar.querySelector("#msearch");
  var sr = sidebar.querySelector(".search-results");
  function esc(s) { return s.replace(/[&<>"]/g, function (c) { return { "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" }[c]; }); }
  function runSearch() {
    var q = si.value.trim().toLowerCase();
    if (!q || !window.SB_SEARCH) { sr.hidden = true; sr.innerHTML = ""; return; }
    var hits = [];
    window.SB_SEARCH.forEach(function (e) {
      var t = e.t.toLowerCase(), d = (e.d || "").toLowerCase(), score = 0;
      if (t === q) score = 100; else if (t.indexOf(q) === 0) score = 80;
      else if (t.indexOf(q) > -1) score = 60; else if (d.indexOf(q) > -1) score = 30;
      else if (e.p.toLowerCase().indexOf(q) > -1) score = 20;
      if (score) hits.push([score, e]);
    });
    hits.sort(function (a, b) { return b[0] - a[0]; });
    if (!hits.length) { sr.hidden = false; sr.innerHTML = '<p class="search-empty">No matches.</p>'; return; }
    sr.hidden = false;
    sr.innerHTML = hits.slice(0, 12).map(function (h) {
      var e = h[1];
      return '<a class="search-hit" href="' + e.u + '"><strong>' + esc(e.t) + "</strong><small>" +
        esc(e.p) + (e.k === "app" ? " \u00b7 app" : "") + "</small></a>";
    }).join("");
  }
  if (si) {
    si.addEventListener("input", runSearch);
    si.addEventListener("keydown", function (e) {
      if (e.key === "Escape") { si.value = ""; runSearch(); si.blur(); }
      if (e.key === "Enter") { var f = sr.querySelector("a"); if (f) f.click(); }
    });
  }

  // ---- Interactive hero gallery (index only) ----
  var stage = document.getElementById("hero-stage");
  if (stage) {
    var FRAMES = [
      ["ui/modern_home.png", "HOME", "Home / module select", "interface.html"],
      ["ui/classic_wifi_scan.png", "WI-FI", "Wi-Fi network scan", "wifi.html"],
      ["ui/wifi_detail.png", "DETAIL", "Access-point detail", "wifi.html"],
      ["ui/modern_settings.png", "SETTINGS", "Settings", "interface.html"],
      ["ui/modern_storage.png", "STORAGE", "Storage / SD browser", "files.html"],
      ["ui/modern_card_info.png", "CARD", "microSD card info", "files.html"],
      ["ui/modern_display.png", "DISPLAY", "Display & theme", "interface.html"],
      ["ui/boot_screen.png", "BOOT", "Boot self-test", "diagnostics.html"]
    ];
    var shot = document.getElementById("hero-shot");
    var cap = document.getElementById("hero-cap");
    var open = document.getElementById("hero-open");
    var tabsEl = document.getElementById("hero-tabs");
    var pauseBtn = stage.querySelector("[data-hero-pause]");
    var idx = 0, timer = null;
    var reduce = window.matchMedia && window.matchMedia("(prefers-reduced-motion: reduce)").matches;

    // preload
    FRAMES.forEach(function (f) { var i = new Image(); i.src = f[0]; });
    tabsEl.innerHTML = FRAMES.map(function (f, i) {
      return '<button type="button" role="tab" data-i="' + i + '" aria-selected="' + (i === 0) + '">' + f[1] + "</button>";
    }).join("");
    var tabBtns = tabsEl.querySelectorAll("button");

    function show(i) {
      idx = (i + FRAMES.length) % FRAMES.length;
      var f = FRAMES[idx];
      shot.src = f[0]; shot.alt = "Skull Breaker V3 — " + f[2];
      cap.textContent = f[2]; open.setAttribute("href", f[3]);
      tabBtns.forEach(function (b, bi) { b.setAttribute("aria-selected", bi === idx); });
    }
    function stop() { if (timer) { clearInterval(timer); timer = null; } pauseBtn.setAttribute("aria-pressed", "true"); pauseBtn.textContent = "Play"; }
    function start() { if (reduce) return; stop(); timer = setInterval(function () { show(idx + 1); }, 3600); pauseBtn.setAttribute("aria-pressed", "false"); pauseBtn.textContent = "Pause"; }

    tabBtns.forEach(function (b) { b.addEventListener("click", function () { show(+b.getAttribute("data-i")); stop(); }); });
    stage.querySelector("[data-hero-prev]").addEventListener("click", function () { show(idx - 1); stop(); });
    stage.querySelector("[data-hero-next]").addEventListener("click", function () { show(idx + 1); stop(); });
    pauseBtn.addEventListener("click", function () { if (timer) stop(); else start(); });
    if (!reduce) start();
  }

  // ---- Footer (appended to main if the page didn't supply one) ----
  if (!main.querySelector(".footer")) {
    var f = document.createElement("footer");
    f.className = "footer";
    f.innerHTML = 'SKULL BREAKER V3 / FIRMWARE v3.0.0 / <a href="' + REPO + '">SOURCE</a>';
    main.appendChild(f);
  }
})();
