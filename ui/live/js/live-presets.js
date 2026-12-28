/*
 * Block presets in the LIVE block editor: the editor's preset bar
 * (preset-bar.js), with the mixing-desk presets first. On an FX bus engine
 * a preset keeps the mix and the dry kill, so the return stays all wet.
 * User presets are the engine's, shared with the rig editor.
 * Plain script: window.HepLivePresets.
 */
(function (global) {
  'use strict';

  const PM = global.HepPresetModel;
  const A = global.HepAssets;
  const FX_ENGINE = /^fx\d+$/;
  const WET_ONLY = ['mix', 'kill_dry'];

  /** Params no preset touches on this node of the console. */
  const keptOn = (nodeId) => (FX_ENGINE.test(nodeId) ? WET_ONLY : []);

  /**
   * @param {{client: object, toast(text: string): void, describeError(e: any): string,
   *          node(id: string): (object|null), descriptor(node: object): (object|null),
   *          rewire(graphOf: Function, then: string): void}} ctx
   */
  function create(ctx) {
    /** Values, and files when they change: files need a graph change, values alone do not. */
    function apply(nodeId, values, assets, valueOf, setOne) {
      for (const [id, v] of PM.changes(values, valueOf)) setOne(id, v);
      if (!assets) return;
      ctx.rewire((g) => Object.entries(assets).reduce((doc, [slot, id]) => A.withAsset(doc, nodeId, slot, id), g), nodeId);
    }

    /** The bar for a block, or null when it has nothing to preset. */
    function bar(nodeId, local) {
      const node = () => ctx.node(nodeId);
      const d = node() && ctx.descriptor(node());
      if (!d || !d.params.some((p) => p.type !== 'trigger') || !global.HepPresetBar) return null;
      return global.HepPresetBar.create({
        nodeId,
        descriptor: () => d,
        valueOf: local.valueOf,
        assets: () => Object.assign({}, node() && node().assets),
        apply: (values, assets) => apply(nodeId, values, assets, local.valueOf, local.set),
        userPresets: () => ctx.client.presets(),
        save: (name, params, assets) => ctx.client.savePreset(d.type, name, params, assets),
        remove: (name) => ctx.client.removePreset(d.type, name),
        toast: ctx.toast,
        describeError: ctx.describeError,
        keep: keptOn(nodeId),
        deskFirst: true,
      });
    }

    return { bar };
  }

  const api = { create, keptOn };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepLivePresets = api;
})(typeof window !== 'undefined' ? window : globalThis);
