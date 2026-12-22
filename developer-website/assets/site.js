// Offline site enhancements: theme toggle, local nav filter, copy buttons.
(function () {
  "use strict";
  var root = document.documentElement;
  try {
    var saved = window.localStorage.getItem("edgeflow-theme");
    if (saved === "light" || saved === "dark") root.setAttribute("data-theme", saved);
  } catch (e) { /* localStorage unavailable: keep default */ }

  var toggle = document.getElementById("theme-toggle");
  if (toggle) {
    toggle.addEventListener("click", function () {
      var next = root.getAttribute("data-theme") === "light" ? "dark" : "light";
      root.setAttribute("data-theme", next);
      try { window.localStorage.setItem("edgeflow-theme", next); } catch (e) {}
    });
  }

  var search = document.getElementById("site-search");
  var links = document.querySelectorAll("#nav-links a");
  if (search) {
    search.addEventListener("input", function () {
      var q = search.value.trim().toLowerCase();
      links.forEach(function (link) {
        var text = (link.textContent || "").toLowerCase();
        link.classList.toggle("is-hidden", q !== "" && text.indexOf(q) === -1);
      });
      var cards = document.querySelectorAll("#feature-grid .card");
      cards.forEach(function (card) {
        var text = (card.textContent || "").toLowerCase();
        card.classList.toggle("is-hidden", q !== "" && text.indexOf(q) === -1);
      });
    });
  }

  document.querySelectorAll(".sample").forEach(function (sample) {
    var button = sample.querySelector(".copy");
    var pre = sample.querySelector("pre");
    if (!button || !pre) return;
    button.addEventListener("click", function () {
      var text = pre.innerText;
      var done = function () { button.textContent = "Copied"; setTimeout(function () { button.textContent = "Copy"; }, 1200); };
      if (navigator.clipboard && navigator.clipboard.writeText) {
        navigator.clipboard.writeText(text).then(done, function () {});
      } else {
        try { window.prompt("Copy code", text); } catch (e) {}
      }
    });
  });

  // Keep keyboard focus visible and arrow keys usable in nav.
  var navLinks = Array.prototype.slice.call(links);
  links.forEach(function (link) {
    link.addEventListener("keydown", function (event) {
      var i = navLinks.indexOf(link);
      if (event.key === "ArrowDown" && i + 1 < navLinks.length) { navLinks[i + 1].focus(); event.preventDefault(); }
      if (event.key === "ArrowUp" && i > 0) { navLinks[i - 1].focus(); event.preventDefault(); }
    });
  });
})();
