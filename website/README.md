# The EndBullet website

A static site (plain HTML, CSS and a little JavaScript, no build step) published with GitHub
Pages at https://greddode.github.io/EndBullet/ by `.github/workflows/pages.yml`.

## Turning it on

1. On GitHub, open **Settings > Pages** and set **Source** to **GitHub Actions**.
2. Merge this folder into `main`. The **Website** workflow publishes it, and again whenever
   something in `website/` changes. You can also run it by hand from the **Actions** tab.

## Looking at it locally

    python3 -m http.server -d website 8000

then open http://localhost:8000.

## Notes

- The download buttons link to the latest release page. `site.js` asks GitHub's API for the
  newest published release and points each button at its file, matched by the end of the name
  (`data-asset` in `index.html`). Drafts are skipped, so publish a release for it to show.
- `images/logo.svg` is the editor's placeholder icon. Replace it (and `images/social.png`, the
  picture shown when the link is shared) when there is a real logo.
- `images/editor-ui.webp` is a screenshot of the editor's UI workspace.
- Guides are not copied here: the Docs section links to the wiki, so there is one place to edit them.
