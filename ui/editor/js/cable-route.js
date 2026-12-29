/*
 * Geometry of the graph's cables. A short forward cable is a curve; one that wraps to the
 * next row, or jumps over blocks, runs through the gap below its row on a track of its own,
 * so cables sharing a gap never lie on one another. Pure. Plain script: window.HepCableRoute;
 * also a CommonJS module for the tests.
 */
(function (global) {
  'use strict';

  const RADIUS = 6;
  const MAX_STAGGER = 3; // drops stay inside the gap between blocks

  /** 'curve' for a short forward cable, 'gap' for a wrap or a jump over blocks. */
  const kindOf = (p, q, o) => (q.x < p.x || q.x - p.x > 1.5 * o.colW ? 'gap' : 'curve');

  /**
   * Segments [{p, q, …}] → the same with {kind, track, tracks}. Within one gap, tracks go by
   * where a cable drops: the one dropping further right runs lower and rises further left.
   */
  function assignTracks(segs, o) {
    const out = segs.map((s) => Object.assign({}, s, { kind: kindOf(s.p, s.q, o), track: 0, tracks: 1 }));
    const gaps = new Map();
    out.forEach((s, i) => {
      if (s.kind !== 'gap') return;
      const key = Math.round(s.p.rowBottom);
      if (!gaps.has(key)) gaps.set(key, []);
      gaps.get(key).push(i);
    });
    for (const list of gaps.values()) {
      // Same drop point (a split's branches): the upper one goes outside, so none crosses another.
      const sorted = list.slice().sort((a, b) => out[a].p.x - out[b].p.x || out[b].p.y - out[a].p.y);
      sorted.forEach((i, k) => Object.assign(out[i], { track: k, tracks: sorted.length }));
    }
    return out;
  }

  /** Points of a gap route: out of p, down to its track, along, up left of q, into q. */
  function gapPoints(p, q, track, tracks, o) {
    const step = Math.min(o.step, (o.gap - 8) / Math.max(1, tracks));
    const y = p.rowBottom + 4 + (track + 0.5) * step;
    const down = p.x + o.inset + Math.min(track, MAX_STAGGER) * o.step;
    const up = q.x - o.inset - track * o.step;
    return [[p.x, p.y], [down, p.y], [down, y], [up, y], [up, q.y], [q.x, q.y]];
  }

  /** An orthogonal polyline with its corners rounded. */
  function rounded(points, radius) {
    const r0 = radius === undefined ? RADIUS : radius;
    let d = `M ${points[0][0]} ${points[0][1]}`;
    for (let i = 1; i < points.length - 1; i++) {
      const [px, py] = points[i - 1];
      const [cx, cy] = points[i];
      const [nx, ny] = points[i + 1];
      const r = Math.min(r0, Math.hypot(cx - px, cy - py) / 2, Math.hypot(nx - cx, ny - cy) / 2);
      const toward = (fx, fy, tx, ty, len) => {
        const l = Math.hypot(tx - fx, ty - fy) || 1;
        return [fx + ((tx - fx) / l) * len, fy + ((ty - fy) / l) * len];
      };
      const [ax, ay] = toward(cx, cy, px, py, r);
      const [bx, by] = toward(cx, cy, nx, ny, r);
      d += ` L ${ax} ${ay} Q ${cx} ${cy} ${bx} ${by}`;
    }
    const last = points[points.length - 1];
    return d + ` L ${last[0]} ${last[1]}`;
  }

  /** A forward curve between two anchors. */
  function curve(p, q) {
    const dx = Math.max(24, (q.x - p.x) / 2);
    return `M ${p.x} ${p.y} C ${p.x + dx} ${p.y}, ${q.x - dx} ${q.y}, ${q.x} ${q.y}`;
  }

  /**
   * An orthogonal polyline shifted sideways by `d` (a stereo cable's left side at −d, right at +d):
   * every segment moves along its normal, so the two sides stay apart on each stretch.
   */
  function offset(points, d) {
    const normal = (i) => { // of segment i → i+1; a horizontal one moving right shifts down for d > 0
      const [x0, y0] = points[i];
      const [x1, y1] = points[i + 1];
      const l = Math.hypot(x1 - x0, y1 - y0) || 1;
      return [-(y1 - y0) / l, (x1 - x0) / l];
    };
    const last = points.length - 1;
    return points.map(([x, y], i) => {
      const a = i > 0 ? normal(i - 1) : null;
      const b = i < last ? normal(i) : null;
      const nx = (a ? a[0] : 0) + (b && (!a || a[0] !== b[0]) ? b[0] : 0);
      const ny = (a ? a[1] : 0) + (b && (!a || a[1] !== b[1]) ? b[1] : 0);
      return [x + d * nx, y + d * ny];
    });
  }

  const api = { kindOf, assignTracks, gapPoints, rounded, curve, offset, RADIUS };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepCableRoute = api;
})(typeof window !== 'undefined' ? window : globalThis);
