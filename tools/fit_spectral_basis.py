"""Reproduce the spectral RGB basis in SpectralPath.cpp. No files written."""
from pathlib import Path
import numpy as np


def fit():
    source = Path(__file__).resolve().parents[1] / "data/spectra/daylight.inc"
    rows = [np.fromstring(line[1:line.index('}')], sep=',')
            for line in source.read_text().splitlines() if line.startswith('{')]
    nm, x, y, z, d65 = np.array(rows).T
    matrix = np.array([[12831/3959, -329/214, -1974/3959],
                       [-851781/878810, 1648619/878810, 36519/878810],
                       [705/12673, -2585/12673, 705/667]])
    sensor = matrix @ np.stack((x, y, z)) * d65
    sensor[:, [0, -1]] *= .5
    sensor /= sensor.sum(axis=1)[:, None]
    u = (nm-550)/100
    terms = np.stack((np.ones_like(u), u, u*u), axis=1)
    target = np.eye(3)[:, [0, 2]]

    def rb(k):
        # Softmax with green logit zero. Matching R and B then matches G
        # because each wavelength sums to one and white is normalized.
        logits = terms @ k
        shift = np.maximum(0., logits.max(axis=1))[:, None]
        values = np.exp(logits - shift)
        return values / (np.exp(-shift) + values.sum(axis=1)[:, None])

    k = np.array([[-3., -4.], [9., -8.], [0., 0.]])
    for _ in range(50):
        f = rb(k)
        residual = target - sensor @ f
        error = np.max(abs(residual))
        if error < 1e-14:
            return k
        jac = np.einsum("in,nj,njl,nk->ijkl", sensor, f, np.eye(2)[None, :, :] - f[:, None, :], terms)
        delta = np.linalg.solve(jac.reshape(6, 6), residual.reshape(6)).reshape(3, 2)
        for power in range(40):
            candidate = k + delta * 2.**(-power)
            if np.max(abs(target - sensor @ rb(candidate))) < error:
                k = candidate
                break
        else:
            break
    raise RuntimeError("Unable to match the three primaries")


if __name__ == "__main__":
    np.set_printoptions(precision=17)
    print(fit())
