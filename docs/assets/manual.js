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
  var html = "";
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

  // ---- Footer (appended to main if the page didn't supply one) ----
  if (!main.querySelector(".footer")) {
    var f = document.createElement("footer");
    f.className = "footer";
    f.innerHTML = 'SKULL BREAKER V3 / FIRMWARE v3.0.0 / <a href="' + REPO + '">SOURCE</a>';
    main.appendChild(f);
  }
})();
