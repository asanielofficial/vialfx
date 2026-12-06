# Screenshots

The images in `docs/images/` are real captures of the plugin. Run the **Screenshots** workflow (Actions tab) to
rebuild the standalone, drive it with `shoot.sh` and `shots.inc.sh` (xdotool clicks at fixed 1600x1000 positions)
under Xvfb with software OpenGL, and commit the raw PNGs to `docs/screenshots/raw/`. The published images are
those with the top 57 pixels (title bar and the standalone's audio banner) cropped off:

```
convert docs/screenshots/raw/<name>.png -crop 1600x943+0+57 +repage -strip -colors 256 docs/images/<new-name>.png
```

Click positions depend on the layout, so re-check the raw images after the interface changes.
