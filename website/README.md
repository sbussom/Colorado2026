# Colorado 2026 trip website

Scott’s Colorado Adventure — family of 7 in an RV, June 2026.

## What’s here

- Hero with trip brand and journey CTA
- Day-by-day route timeline
- GPS photo map and a link to the Roadtrippers route
- Filterable gallery (569 photos & videos)
- Insta360 360° clip links

Media files (full-resolution photos, hero video) are loaded from the existing Netlify deploy at `https://colorado2026.netlify.app/`. Thumbnails for the day strip live in `assets/days/`.

## Local preview

```bash
cd website
python3 -m http.server 5173
```

Open `http://localhost:5173`.

## Deploy

Publish this folder to any static host. Photos and the hero video still load from the existing Netlify media host at `https://colorado2026.netlify.app/`. To self-host media later, copy `photos/`, `thumbnails/`, `hero/`, and `logo/` into this folder and set `mediaBase` in `data/trip.json` to `./`.

GitHub Pages can serve this folder at `https://sbussom.github.io/Colorado2026/` after Pages is enabled for the repository with GitHub Actions as the source. The workflow in `.github/workflows/pages.yml` deploys this folder.
