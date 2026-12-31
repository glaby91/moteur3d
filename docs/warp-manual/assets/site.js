(function () {
  "use strict";
  var root = document.documentElement;
  var theme = document.getElementById("theme");
  function readTheme() {
    try { return localStorage.getItem("warp-manual-theme"); } catch (_) { return null; }
  }
  function saveTheme(value) {
    try { localStorage.setItem("warp-manual-theme", value); } catch (_) {}
  }
  function applyTheme(value) {
    root.dataset.theme = value;
    if (theme) {
      theme.textContent = value === "dark" ? "Clair" : "Sombre";
      theme.setAttribute("aria-label", value === "dark" ? "Passer au thème clair" : "Passer au thème sombre");
    }
  }
  var stored = readTheme();
  if (stored === "dark" || stored === "light") applyTheme(stored);
  else applyTheme(window.matchMedia && window.matchMedia("(prefers-color-scheme: dark)").matches ? "dark" : "light");
  if (theme) theme.addEventListener("click", function () {
    var next = root.dataset.theme === "dark" ? "light" : "dark";
    applyTheme(next);
    saveTheme(next);
  });
  var input = document.getElementById("search");
  var results = document.getElementById("search-results");
  if (!input || !results) return;
  function fold(s) {
    return s.toLowerCase().normalize("NFD").replace(/[\u0300-\u036f]/g, "");
  }
  function close() { results.hidden = true; }
  function render() {
    var q = fold(input.value.trim());
    results.replaceChildren();
    if (!q) { close(); return; }
    var terms = q.split(/\s+/);
    var matches = (window.WARP_SEARCH || []).map(function (p) {
      var title = fold(p.title + " " + p.description);
      var body = fold(p.text);
      var score = terms.every(function (t) { return title.includes(t) || body.includes(t); })
        ? terms.reduce(function (n, t) { return n + (title.includes(t) ? 5 : 1); }, 0) : 0;
      return {page: p, score: score};
    }).filter(function (x) { return x.score > 0; }).sort(function (a, b) { return b.score - a.score; }).slice(0, 8);
    if (!matches.length) {
      var empty = document.createElement("p");
      empty.textContent = "Aucun chapitre trouvé.";
      results.appendChild(empty);
    }
    matches.forEach(function (item) {
      var a = document.createElement("a");
      a.href = item.page.href;
      var title = document.createElement("strong");
      title.textContent = item.page.title;
      var detail = document.createElement("small");
      detail.textContent = item.page.description;
      a.append(title, detail);
      results.appendChild(a);
    });
    results.hidden = false;
  }
  input.addEventListener("input", render);
  input.addEventListener("focus", function () { if (input.value.trim()) render(); });
  document.addEventListener("keydown", function (e) {
    if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === "k") {
      e.preventDefault(); input.focus(); input.select();
    }
    if (e.key === "Escape" && !results.hidden) { close(); input.focus(); }
    if (e.key === "ArrowDown" && document.activeElement === input && !results.hidden) {
      var first = results.querySelector("a");
      if (first) { e.preventDefault(); first.focus(); }
    }
  });
  document.addEventListener("click", function (e) {
    if (!e.target.closest(".search-wrap")) close();
  });
  document.addEventListener("focusin", function (e) {
    if (!e.target.closest(".search-wrap")) close();
  });
}());
