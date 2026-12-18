// Points the download buttons at the files of the newest published release.
// Without JavaScript, or if GitHub's API can't be reached, the buttons keep their
// link to the latest release page, so nothing breaks.
(function () {
  var api = "https://api.github.com/repos/Greddode/EndBullet/releases/latest";
  fetch(api, { headers: { Accept: "application/vnd.github+json" } })
    .then(function (r) { return r.ok ? r.json() : null; })
    .then(function (rel) {
      if (!rel || !rel.tag_name) return;
      document.querySelectorAll(".js-version").forEach(function (el) {
        el.textContent = rel.tag_name;
      });
      var line = document.querySelector(".js-release-line");
      if (line) {
        line.innerHTML = 'The newest version is <a href="' + rel.html_url + '">' +
          rel.tag_name.replace(/[<>&"]/g, "") + "</a>.";
      }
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
