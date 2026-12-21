"""Physically based wake: linear deep-water wave simulation driven by a moving hull pressure field.

Equations (linearised potential flow, deep water), solved spectrally in the boat frame:
    d(eta)/dt = |k| * phi          d(phi)/dt = -g * eta - p_hull / rho
The flow moves past the boat at speed U (exact spectral shift each step). Dispersion omega^2 = g|k| is exact,
so the Kelvin wedge, transverse/divergent waves and the narrowing of the wake at high Froude number all emerge
by themselves. A sponge layer absorbs waves at the domain edges.
Foam is a scalar field: sourced by prop wash (behind the transom), spray along the chines and breaking crests
(steepness > threshold), advected aft, diffused, and decaying over ~25 s.
"""
import math

import numpy as np
from scipy.ndimage import gaussian_filter, shift

G, RHO = 9.81, 1025.0


class WakeSim:
    def __init__(self, U=16.0, length=7.9, beam=2.7, draft=0.30, x0=-140.0, x1=25.0, half_y=45.0, nx=1024, ny=576,
                 transom_x=-4.1, seed=0):
        self.U, self.L, self.B, self.T = U, length, beam, draft
        self.x = np.linspace(x0, x1, nx, endpoint=False)
        self.y = np.linspace(-half_y, half_y, ny, endpoint=False)
        self.dx, self.dy = self.x[1] - self.x[0], self.y[1] - self.y[0]
        self.X, self.Y = np.meshgrid(self.x, self.y, indexing="ij")
        kx = 2 * np.pi * np.fft.fftfreq(nx, self.dx)
        ky = 2 * np.pi * np.fft.fftfreq(ny, self.dy)
        self.KX, self.KY = np.meshgrid(kx, ky, indexing="ij")
        self.K = np.hypot(self.KX, self.KY)
        self.eta = np.zeros((nx, ny))
        self.phi = np.zeros((nx, ny))
        self.foam = np.zeros((nx, ny))
        self.transom = transom_x
        self.rng = np.random.default_rng(seed)
        # hull pressure: planing hull carries its weight on the aft ~60 % of its length; smooth Gaussian footprint
        bow_x = transom_x + length
        xc = transom_x + 0.33 * length
        p = np.exp(-((self.X - xc) / (0.32 * length)) ** 2) * np.exp(-(self.Y / (0.42 * beam)) ** 4)
        p *= np.clip((bow_x - 0.25 * length - self.X) / (0.2 * length), 0, 1)
        p *= np.clip((self.X - transom_x) / 0.4 + 1, 0, 1)
        self.p = RHO * G * draft * p / p.max()
        # sponge: damp everything near the edges (no wrap-around)
        ex = np.minimum((self.X - x0) / 25.0, (x1 - self.X) / 8.0)
        ey = (half_y - np.abs(self.Y)) / 12.0
        self.sponge = np.clip(np.minimum(ex, ey), 0, 1) ** 2
        self.t = 0.0

    def step(self, dt):
        U = self.U
        # symplectic Euler in spectral space + small high-k viscosity
        eh = np.fft.fft2(self.eta)
        ph = np.fft.fft2(self.phi)
        ph = ph - dt * (G * eh + np.fft.fft2(self.p) / RHO)
        eh = eh + dt * self.K * ph
        visc = np.exp(-dt * 2e-3 * self.K ** 2)
        adv = np.exp(-1j * self.KX * (-U) * dt)     # flow moves aft (-x) at U in the boat frame
        eh, ph = eh * visc * adv, ph * visc * adv
        self.eta = np.real(np.fft.ifft2(eh)) * (1 - (1 - self.sponge) * 0.08)
        self.phi = np.real(np.fft.ifft2(ph)) * (1 - (1 - self.sponge) * 0.08)
        # foam
        d = self.transom - self.X
        behind = d > 0
        wash = np.exp(-(self.Y / (0.32 * self.B + 0.03 * np.maximum(d, 0))) ** 2) * np.exp(-np.maximum(d, 0) / 9.0) * behind
        turb = gaussian_filter(self.rng.random(self.foam.shape), 1.5)
        gx, gy = np.gradient(self.eta, self.dx, self.dy)
        steep = np.hypot(gx, gy)
        chine = np.exp(-((np.abs(self.Y) - 0.5 * self.B - 0.2) / 0.3) ** 2) * ((self.X > self.transom) & (self.X < self.transom + 0.55 * self.L))
        src = 3.0 * wash * (0.15 + 1.4 * turb ** 3) + 1.5 * np.clip(steep - 0.16, 0, None) * 6 + 1.2 * chine
        self.foam = self.foam + dt * src
        self.foam = shift(self.foam, (-U * dt / self.dx, 0), order=1, mode="constant")
        self.foam = gaussian_filter(self.foam, 0.25) * math.exp(-dt / 14.0)
        self.foam = np.clip(self.foam, 0, 1.5)
        self.t += dt

    def spin_up(self, seconds, dt=1 / 60):
        for _ in range(int(seconds / dt)):
            self.step(dt)
