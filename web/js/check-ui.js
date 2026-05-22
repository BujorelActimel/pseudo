function initCheckDiagnostics(Module, editor, monaco) {
    let timeout = null;

    function runCheck() {
        const model = editor.getModel();
        if (!model || !Module || !Module._pseudo_check) return;

        const source = editor.getValue();
        const ptr = Module.allocateUTF8(source);
        const resPtr = Module._pseudo_check(ptr);
        Module._free(ptr);

        if (!resPtr) {
            monaco.editor.setModelMarkers(model, 'pseudo-check', []);
            return;
        }
        const json = Module.UTF8ToString(resPtr);
        Module._pseudo_free_output(resPtr);

        let diags;
        try {
            diags = JSON.parse(json);
        } catch (e) {
            monaco.editor.setModelMarkers(model, 'pseudo-check', []);
            return;
        }

        const markers = diags.map(d => ({
            severity: d.severity === 'error'   ? monaco.MarkerSeverity.Error   :
                      d.severity === 'warning' ? monaco.MarkerSeverity.Warning :
                                                 monaco.MarkerSeverity.Info,
            message: `[${d.code}] ${d.message}`,
            startLineNumber: d.line,
            startColumn: d.col,
            endLineNumber: d.line,
            endColumn: model.getLineLength(d.line) + 1,
        }));
        monaco.editor.setModelMarkers(model, 'pseudo-check', markers);
    }

    editor.onDidChangeModelContent(() => {
        clearTimeout(timeout);
        timeout = setTimeout(runCheck, 500);
    });

    // Run once at startup (after WASM is ready)
    setTimeout(runCheck, 600);
}
