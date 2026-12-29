'use strict';
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const R = require('../js/cable-route.js');

const opts = { colW: 168, gap: 34, inset: 14, step: 6 };
const at = (x, y, rowBottom) => ({ x, y, rowBottom });

test('a short forward cable is a curve, a wrap or a long jump runs below the row', () => {
  assert.equal(R.kindOf(at(100, 50, 120), at(144, 50, 120), opts), 'curve');
  assert.equal(R.kindOf(at(900, 50, 120), at(40, 200, 270), opts), 'gap');
  assert.equal(R.kindOf(at(100, 50, 120), at(700, 50, 120), opts), 'gap');
});

test('cables sharing a gap get their own tracks: the one dropping further right goes lower', () => {
  const segs = [{ p: at(1300, 50, 120), q: at(40, 200, 270) }, { p: at(1000, 80, 120), q: at(40, 210, 270) }, { p: at(300, 50, 400), q: at(40, 500, 560) }];
  assert.deepEqual(R.assignTracks(segs, opts).map((s) => [s.track, s.tracks]), [[1, 2], [0, 2], [0, 1]]);
});

test('a gap route drops, runs along its track and rises left of the others', () => {
  const pts = R.gapPoints(at(1000, 80, 120), at(40, 210, 270), 1, 2, opts);
  const y = pts[2][1];
  assert.ok(y > 120 && y < 120 + opts.gap, 'the track stays inside the gap between rows');
  assert.deepEqual(pts[0], [1000, 80]);
  assert.deepEqual(pts[pts.length - 1], [40, 210]);
  const rise = pts[3][0];
  assert.equal(rise, 40 - opts.inset - opts.step, 'the lower track rises one step further left');
});

test('rounded corners keep the ends and bend at each corner', () => {
  const d = R.rounded([[0, 0], [100, 0], [100, 50]], 6);
  assert.match(d, /^M 0 0 L 94 0 Q 100 0 100 6 L 100 50$/);
});

test('two branches of one split wrapping together drop apart: the upper one outside and lower', () => {
  const segs = [{ p: at(1000, 40, 120), q: at(40, 200, 270) }, { p: at(1000, 90, 120), q: at(40, 230, 270) }];
  const [top, bottom] = R.assignTracks(segs, opts);
  assert.deepEqual([top.track, bottom.track], [1, 0]);
  const dropTop = R.gapPoints(top.p, top.q, top.track, top.tracks, opts)[1][0];
  const dropBottom = R.gapPoints(bottom.p, bottom.q, bottom.track, bottom.tracks, opts)[1][0];
  assert.ok(dropTop > dropBottom);
});

test('a stereo gap route is two parallel paths: apart on the horizontals and the verticals', () => {
  const pts = [[0, 0], [20, 0], [20, 40], [-20, 40], [-20, 80], [0, 80]];
  const l = R.offset(pts, -2);
  const r = R.offset(pts, 2);
  assert.deepEqual(l[0], [0, -2]); // left above at the start, like the straight cables
  assert.deepEqual(r[0], [0, 2]);
  assert.equal(Math.abs(l[1][0] - r[1][0]), 4, 'the drop splits in two');
  assert.equal(Math.abs(l[3][1] - r[3][1]), 4, 'the return splits in two');
  assert.deepEqual(r[r.length - 1], [0, 82]);
});

test('the gap between rows grows with the cables wrapping through it, and so do the curves', () => {
  assert.equal(R.gapFor(1, opts), opts.gap, 'one or two cables fit the usual gap');
  assert.equal(R.gapFor(2, opts), opts.gap);
  assert.ok(R.gapFor(6, opts) > opts.gap, 'six need more room');
  assert.ok(R.gapFor(6, opts) > R.gapFor(4, opts));
  assert.ok(R.radiusFor(6) > R.radiusFor(1), 'wider curves when many cables turn together');
  assert.ok(R.radiusFor(20) <= 14, 'but never huge');
});

test('in a wider gap the tracks spread over it', () => {
  const wide = R.gapPoints(at(1000, 80, 120), at(40, 400, 470), 5, 6, Object.assign({}, opts, { gap: R.gapFor(6, opts) }));
  assert.ok(wide[2][1] < 120 + R.gapFor(6, opts));
  assert.ok(wide[2][1] > 120 + opts.gap - 10, 'the last track uses the extra room');
});

test('cables heading right through a gap: the one dropping further left runs lower, so none crosses', () => {
  const segs = [{ p: at(690, 50, 120), q: at(1060, 300, 400) }, { p: at(1015, 50, 120), q: at(1060, 500, 600) }];
  const [a, b] = R.assignTracks(segs, opts);
  assert.ok(a.track > b.track);
  const pa = R.gapPoints(a.p, a.q, a.track, a.tracks, opts);
  const pb = R.gapPoints(b.p, b.q, b.track, b.tracks, opts);
  assert.ok(pb[3][0] > pa[3][0], 'the upper one comes down right of the lower one');
});

test('wrapping back, the cable going deeper into the next row rises further left (no crossing)', () => {
  // Two branches of a parallel wrap: the delay's (row end, to a block on the next row) and the
  // vocoder's reverb (to a pass below that block, deeper).
  const delay = { p: at(2200, 140, 560), q: at(276, 740, 860) };
  const vocoder = { p: at(1865, 420, 560), q: at(276, 1015, 1030) };
  const [d, v] = R.assignTracks([delay, vocoder], opts);
  const pd = R.gapPoints(d.p, d.q, d.track, d.tracks, opts, d.dirTrack, d.riseRank);
  const pv = R.gapPoints(v.p, v.q, v.track, v.tracks, opts, v.dirTrack, v.riseRank);
  assert.ok(pv[3][0] < pd[3][0], 'the deeper one rises outside');
  assert.ok(pd[2][1] > pv[2][1], 'the one dropping further right still runs lower');
});
