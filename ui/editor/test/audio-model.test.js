'use strict';
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const A = require('../js/audio-model.js');

const dev = (uid, inputs, outputs, rates, extra) => Object.assign({
  uid, name: uid, transport: 'USB', inputs, outputs, commonSampleRates: rates, currentSampleRate: rates[0],
  bufferFrames: { min: 16, max: 4096, current: 512 }, defaultInput: false, defaultOutput: false,
}, extra || {});

const list = {
  current: 'hep.sim', currentInput: 'hep.sim', inputsFromFile: null,
  devices: [
    dev('hep.sim', 1, 2, [22050, 44100, 48000, 96000], { transport: 'Simulation' }),
    dev('mic', 1, 0, [44100, 48000, 96000], { defaultInput: true }),
    dev('speakers', 0, 2, [44100, 48000], { defaultOutput: true, bufferFrames: { min: 15, max: 1024, current: 512 } }),
    dev('iface', 4, 4, [44100, 48000, 88200, 96000]),
    dev('headset', 1, 0, [16000]),
  ],
};
const hello = { sampleRate: 48000, bufferFrames: 64 };

test('inputs and outputs list the devices with that direction, simulation first', () => {
  assert.deepEqual(A.inputs(list).map((d) => d.uid), ['hep.sim', 'mic', 'iface', 'headset']);
  assert.deepEqual(A.outputs(list).map((d) => d.uid), ['hep.sim', 'speakers', 'iface']);
});

test('the first choice is what is running', () => {
  assert.deepEqual(A.initial(list, hello), { output: 'hep.sim', input: 'hep.sim', rate: 48000, buffer: 64 });
});

test('simulation goes both ways; a real output takes its own inputs or the default input', () => {
  const sim = A.initial(list, hello);
  assert.deepEqual(A.withOutput(list, sim, 'iface'), { output: 'iface', input: 'iface', rate: 48000, buffer: 64 });
  assert.equal(A.withOutput(list, sim, 'speakers').input, 'mic');
  const pair = A.withOutput(list, sim, 'speakers');
  assert.equal(A.withInput(list, pair, 'hep.sim').output, 'hep.sim');
  assert.equal(A.withOutput(list, pair, 'hep.sim').input, 'hep.sim');
  assert.equal(A.withInput(list, sim, 'mic').output, 'speakers'); // the default output
});

test('the input picked for a new output shares a rate with it, the system input first', () => {
  const headsetDefault = Object.assign({}, list, { devices: list.devices.map((d) => Object.assign({}, d, {
    defaultInput: d.uid === 'headset' })) });
  const sim = A.initial(headsetDefault, hello);
  assert.equal(A.withOutput(headsetDefault, sim, 'speakers').input, 'mic'); // the 16 kHz headset shares nothing
  assert.equal(A.withInput(headsetDefault, sim, 'headset').output, 'speakers'); // explicit: kept, even if unusable
});

test('rates are the ones both devices share; a rate no longer offered goes back to automatic', () => {
  const pair = { output: 'speakers', input: 'mic', rate: 96000, buffer: 64 };
  assert.deepEqual(A.rates(list, pair), [44100, 48000]);
  assert.deepEqual(A.rates(list, { output: 'speakers', input: 'headset' }), []);
  assert.equal(A.withInput(list, { output: 'iface', input: 'iface', rate: 96000, buffer: 64 }, 'mic').rate, 96000);
  assert.equal(A.withOutput(list, { output: 'iface', input: 'mic', rate: 96000, buffer: 64 }, 'speakers').rate, null);
});

test('buffer sizes are powers of two inside the range both devices accept', () => {
  assert.deepEqual(A.buffers(list, { output: 'speakers', input: 'mic' }), [16, 32, 64, 128, 256, 512, 1024]);
  assert.deepEqual(A.buffers(list, { output: 'iface', input: 'iface' }), [16, 32, 64, 128, 256, 512, 1024, 2048, 4096]);
  assert.equal(A.withOutput(list, { output: 'iface', input: 'iface', rate: null, buffer: 4096 }, 'speakers').buffer, 1024);
});

test('the request names the output device and the input one only when it differs', () => {
  assert.deepEqual(A.request({ output: 'iface', input: 'iface', rate: null, buffer: 128 }),
    { device: 'iface', inputDevice: null, sampleRate: null, bufferFrames: 128 });
  assert.deepEqual(A.request({ output: 'speakers', input: 'mic', rate: 44100, buffer: 256 }),
    { device: 'speakers', inputDevice: 'mic', sampleRate: 44100, bufferFrames: 256 });
});

test('a choice is usable when both ends are set and they share a rate', () => {
  assert.equal(A.usable(list, { output: 'speakers', input: 'mic', rate: null, buffer: 64 }), true);
  assert.equal(A.usable(list, { output: 'speakers', input: 'headset', rate: null, buffer: 64 }), false);
  assert.equal(A.usable(list, { output: 'speakers', input: '', rate: null, buffer: 64 }), false);
});

test('with the inputs played from a file only the output matters', () => {
  const play = Object.assign({}, list, { inputsFromFile: 'di.wav', currentInput: '' });
  const c = A.initial(play, hello);
  assert.equal(c.input, '');
  assert.equal(A.usable(play, A.withOutput(play, c, 'speakers')), true);
  assert.deepEqual(A.request(A.withOutput(play, c, 'speakers')).inputDevice, null);
});

test('buffer duration in milliseconds', () => {
  assert.equal(A.bufferMs(64, 48000).toFixed(2), '1.33');
});
