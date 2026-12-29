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
  const TRACK = 9;       // px a cable needs in a gap with others
  const EDGE = 8;        // px kept free above the first track and below the last

  /** 'curve' for a short forward cable on its row, 'gap' for a wrap, a jump over blocks or a cable to another row. */
  const kindOf = (p, q, o) => (q.x < p.x || q.x - p.x > 1.5 * o.colW || q.y > p.rowBottom ? 'gap' : 'curve');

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
      // Heading right, the cable dropping further left runs lower; heading back left, the one dropping
      // further right does (same drop point, a split's branches: the upper one outside). Right first.
      const right = (i) => out[i].q.x >= out[i].p.x;
      const order = (a, b) => (right(a) !== right(b) ? (right(a) ? -1 : 1)
        : right(a) ? out[b].p.x - out[a].p.x : out[a].p.x - out[b].p.x || out[b].p.y - out[a].p.y);
      const sorted = list.slice().sort(order);
      const rights = sorted.filter(right).length;
      // dirTrack: the place among the cables going the same way (their drops and rises stagger by it).
      sorted.forEach((i, k) => Object.assign(out[i], { track: k, tracks: sorted.length, dirTrack: right(i) ? k : k - rights }));
      // Wrapping back, where a cable rises goes by how deep it lands: the deeper one rises further
      // left, outside the others, so it never crosses a shallower one going into its block.
      const back = sorted.filter((i) => !right(i)).sort((a, b) => out[a].q.y - out[b].q.y || out[a].track - out[b].track);
      back.forEach((i, k) => { out[i].riseRank = k; });
      sorted.filter(right).forEach((i) => { out[i].riseRank = out[i].dirTrack; });
    }
    return out;
  }

  /** Points of a gap route: out of p, down to its track, along, up left of q, into q. */
  function gapPoints(p, q, track, tracks, o, dirTrack = track, riseRank = dirTrack) {
    const step = (o.gap - 2 * EDGE) / Math.max(1, tracks);
    const y = p.rowBottom + EDGE + (track + 0.5) * step;
    // A wrap drops on the left of the gap between columns; a cable heading right comes down close
    // to its card, on the right of that gap: the two never share a vertical.
    const heading = q.x >= p.x;
    const down = p.x + o.inset + Math.min(dirTrack, MAX_STAGGER) * o.step;
    const up = heading ? q.x - o.step - riseRank * o.step : q.x - o.inset - riseRank * o.step;
    return [[p.x, p.y], [down, p.y], [down, y], [up, y], [up, q.y], [q.x, q.y]];
  }

  /** The gap a row needs below it for `tracks` cables: the usual one, or more when they crowd. */
  const gapFor = (tracks, o) => Math.max(o.gap, 2 * EDGE + tracks * TRACK);

  /** Corner radius for cables turning together: wider as there are more of them. */
  const radiusFor = (tracks) => Math.min(14, RADIUS + 2 * Math.max(0, tracks - 2));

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

  const api = { kindOf, assignTracks, gapPoints, gapFor, radiusFor, rounded, curve, offset, RADIUS };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepCableRoute = api;
})(typeof window !== 'undefined' ? window : globalThis);
