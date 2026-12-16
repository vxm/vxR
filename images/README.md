# images

Render output for every worktree lives here, in the main checkout (the parent of `git rev-parse --git-common-dir`).

Each render saves `images/<group>/<name>.jpg` or `.png` alongside the unfiltered linear `.npy` master (64 bits per RGB channel) and a linear `.exr` (32 bits per channel). The group is the scene stem (`juan_kloofendal`, `cam_from_below`) or a test name (`camera`, `camera-eval`, `camera-prev/<scene>`, `snake`). With no `--out`, vxR writes `images/<scene>/<scene>.jpg` and adds a `.0002` suffix when that file already exists. A relative `--out` is placed under this folder. An absolute `--out` is used as given.

`dof.jpg` and `image.0000116.0000.jpg`, `image.0000135.0000.jpg`, `image.0001403.0000.jpg` in this directory are environment maps referenced by scene files.
