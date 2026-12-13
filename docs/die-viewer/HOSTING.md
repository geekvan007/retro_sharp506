# Hosting the LI3301A Interactive Die Viewer on GitHub Pages

The repository includes a **5-level WebP tile pyramid (`z=0..4`, up to 11,776 × 10,752 px)** for both **TOP (Metal)** and **ST (Poly / Diffusion)** layers totaling **29.5 MB**, ready to host directly on GitHub Pages with no external servers.

## Enable GitHub Pages
1. Push this repository to GitHub (`github.com/<user>/retro_sharp506`).
2. Go to **Settings → Pages → Build and deployment**.
3. Set **Source** to **Deploy from a branch**, select **`main`** and folder **`/docs`**, and click **Save**.
4. Your interactive die viewer will be live at:
   `https://<user>.github.io/retro_sharp506/die-viewer/`

## Local Preview
Run a local HTTP server from `docs/die-viewer`:
```bash
python -m http.server 8765 --directory docs/die-viewer
```
Then open `http://127.0.0.1:8765/index.html` in your browser.
