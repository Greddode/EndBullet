// The download buttons in index.html point at the files of the version in
// <body data-version>. If GitHub has a newer published release, this points
// them at its files instead, so the page keeps up until the next edit.
// Without JavaScript, or if GitHub's API can't be reached, the links stay as written.
(function () {
  var current = document.body.getAttribute("data-version") || "v0";

  function parts(tag) {
    return tag.replace(/^v/, "").split(/[.-]/).map(function (x) { return parseInt(x, 10) || 0; });
  }
  function newer(a, b) {
    var x = parts(a), y = parts(b);
    for (var i = 0; i < 3; i++) {
      if ((x[i] || 0) !== (y[i] || 0)) return (x[i] || 0) > (y[i] || 0);
    }
    return false;
  }

  fetch("https://api.github.com/repos/Greddode/EndBullet/releases/latest",
        { headers: { Accept: "application/vnd.github+json" } })
    .then(function (r) { return r.ok ? r.json() : null; })
    .then(function (rel) {
      if (!rel || !rel.tag_name || !newer(rel.tag_name, current)) return;
      var tag = rel.tag_name.replace(/[<>&"]/g, "");
      document.querySelectorAll(".js-version").forEach(function (el) { el.textContent = tag; });
      var line = document.querySelector(".js-release-line");
      if (line) line.innerHTML = 'The newest version is <a href="' + rel.html_url + '">' + tag + "</a>.";
      var assets = rel.assets || [];
      document.querySelectorAll("[data-asset]").forEach(function (a) {
        var end = a.getAttribute("data-asset");
        for (var i = 0; i < assets.length; i++) {
          if (assets[i].name.slice(-end.length) === end) {
            a.href = assets[i].browser_download_url;
            a.title = assets[i].name;
            return;
          }
        }
      });
    })
    .catch(function () {});
})();
