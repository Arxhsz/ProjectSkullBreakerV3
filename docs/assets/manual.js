/* Skull Breaker V3 field manual — shared chrome.
   Each page sets <body data-page="slug">; this injects the top bar and the
   grouped sidebar navigation, marks the current page, wires the mobile menu
   toggle, and builds an "on this page" list from the <h2> headings in <main>. */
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

  // ---- Top bar ----
  var topbar = document.createElement("header");
  topbar.className = "topbar";
  topbar.innerHTML =
    '<a class="brand" href="index.html"><span class="logo">\u2620</span>' +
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

  // The page body holds only <main>; wrap it in the shell with the sidebar.
  var main = document.querySelector("main");
  var shell = document.createElement("div");
  shell.className = "shell";
  document.body.insertBefore(topbar, document.body.firstChild);
  document.body.insertBefore(shell, main);
  shell.appendChild(sidebar);
  shell.appendChild(main);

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
