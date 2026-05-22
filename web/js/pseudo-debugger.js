    class PseudoDebugger {
      constructor(wasm) {
        this.wasm = wasm;
        this.stepCount = 0;
        this.isProgramDone = false;
        this._previousVars = {};
      }

      reset() {
        this.stepCount = 0;
        this.isProgramDone = false;
        this._previousVars = {};
        if (this.wasm) this.wasm._pseudo_debug_reset();
      }

      setDebugMode(on) {
        if (this.wasm) this.wasm._pseudo_set_debug_mode(on ? 1 : 0);
      }

      step() {
        if (!this.wasm || this.isProgramDone) return { status: 1, line: 0, variables: [], condition: { valid: false } };
        const ptr = this.wasm._pseudo_debug_step();
        const r = this._parse(ptr);
        if (r.status === 1) this.isProgramDone = true;
        r.changedVars = this._changedVars(r.variables);
        this._updatePrev(r.variables);
        this.stepCount++;
        return r;
      }

      getState() {
        if (!this.wasm) return { status: 0, line: 0, variables: [], condition: { valid: false } };
        const ptr = this.wasm._pseudo_debug_get_state();
        return this._parse(ptr);
      }

      getCurrentStep() { return this.stepCount; }

      _parse(ptr) {
        if (!ptr) return { status: 3, line: 0, variables: [], condition: { valid: false } };
        const json = this.wasm.UTF8ToString(ptr);
        this.wasm._pseudo_free_output(ptr);
        try { return JSON.parse(json); }
        catch (e) { return { status: 3, line: 0, variables: [], condition: { valid: false } }; }
      }

      _changedVars(vars) {
        const changed = [];
        for (const v of vars) {
          if (this._previousVars[v.name] !== v.value) changed.push(v.name);
        }
        return changed;
      }

      _updatePrev(vars) {
        this._previousVars = {};
        for (const v of vars) this._previousVars[v.name] = v.value;
      }
    }
