/* 代码编辑器：内嵌 Monaco（VS Code 的编辑器内核）
   - 注册 GoGameScript 语言：语法高亮、括号匹配、自动补全、悬浮说明
   - 补全数据来自引擎 --symbols（所以新加的 C++ 原生函数会自动出现在提示里）
*/
(function (global) {
  let readyPromise = null;
  let monacoRef = null;
  let symbolsCache = [];

  const KEYWORDS = ['setup', 'loop', 'scene', 'let', 'const', 'func', 'async', 'await',
    'wake', 'if', 'else', 'while', 'for', 'in', 'return', 'break', 'continue',
    'true', 'false', 'null'];

  function load() {
    if (readyPromise) return readyPromise;
    readyPromise = new Promise(function (resolve, reject) {
      if (!global.require) { reject(new Error('Monaco 加载失败')); return; }
      global.require.config({ paths: { vs: '/vendor/monaco/vs' } });
      // 指定 worker 位置，否则 Monaco 会去猜路径（猜错就 404）
      if (!global.MonacoEnvironment) {
        global.MonacoEnvironment = {
          getWorkerUrl: function () { return '/vendor/monaco/vs/ggs-worker.js'; }
        };
      }
      global.require(['vs/editor/editor.main'], function () {
        monacoRef = global.monaco;
        registerLanguage(monacoRef);
        resolve(monacoRef);
      }, reject);
    });
    return readyPromise;
  }

  function registerLanguage(monaco) {
    if (monaco.languages.getLanguages().some(function (l) { return l.id === 'ggs'; })) return;

    monaco.languages.register({ id: 'ggs', extensions: ['.ggs'], aliases: ['GoGameScript', 'ggs'] });

    monaco.languages.setMonarchTokensProvider('ggs', {
      defaultToken: '',
      keywords: KEYWORDS,
      tokenizer: {
        root: [
          [/[A-Za-z_\u0080-\uffff][\w\u0080-\uffff]*/, {
            cases: {
              '@keywords': 'keyword',
              '@default': 'identifier'
            }
          }],
          { include: '@whitespace' },
          [/[{}()\[\]]/, '@brackets'],
          [/[<>](?!@symbols)/, '@brackets'],
          [/@symbols/, { cases: { '@operators': 'operator', '@default': '' } }],
          [/\d*\.\d+([eE][\-+]?\d+)?/, 'number.float'],
          [/0[xX][0-9a-fA-F]+/, 'number.hex'],
          [/\d+/, 'number'],
          [/[;,.]/, 'delimiter'],
          [/"([^"\\]|\\.)*$/, 'string.invalid'],
          [/"/, { token: 'string.quote', bracket: '@open', next: '@string' }],
          [/'([^'\\]|\\.)*$/, 'string.invalid'],
          [/'/, { token: 'string.quote', bracket: '@open', next: '@string2' }]
        ],
        string: [
          [/[^\\"]+/, 'string'],
          [/\\./, 'string.escape.invalid'],
          [/"/, { token: 'string.quote', bracket: '@close', next: '@pop' }]
        ],
        string2: [
          [/[^\\']+/, 'string'],
          [/\\./, 'string.escape.invalid'],
          [/'/, { token: 'string.quote', bracket: '@close', next: '@pop' }]
        ],
        whitespace: [
          [/[ \t\r\n]+/, 'white'],
          [/\/\/.*$/, 'comment'],
          [/\/\*/, 'comment', '@comment']
        ],
        comment: [
          [/[^\/*]+/, 'comment'],
          [/\*\//, 'comment', '@pop'],
          [/[\/*]/, 'comment']
        ]
      },
      symbols: /[=><!~?:&|+\-*\/\^%]+/,
      operators: ['+', '-', '*', '/', '%', '=', '>', '<', '!', '~', '?', ':', '==', '<=', '>=',
        '!=', '&&', '||', '++', '--', '+=', '-=', '*=', '/=', '=>']
    });

    monaco.languages.setLanguageConfiguration('ggs', {
      comments: { lineComment: '//', blockComment: ['/*', '*/'] },
      brackets: [['{', '}'], ['[', ']'], ['(', ')']],
      autoClosingPairs: [
        { open: '{', close: '}' },
        { open: '[', close: ']' },
        { open: '(', close: ')' },
        { open: '"', close: '"' },
        { open: "'", close: "'" }
      ],
      surroundingPairs: [
        { open: '{', close: '}' }, { open: '[', close: ']' },
        { open: '(', close: ')' }, { open: '"', close: '"' }, { open: "'", close: "'" }
      ],
      indentationRules: {
        increaseIndentPattern: /(\{|\b(if|else|while|for|func)\b.*)$/,
        decreaseIndentPattern: /^\s*\}/
      }
    });

    // 补全：关键字 + 引擎函数 + 当前文件的用户函数/变量
    monaco.languages.registerCompletionItemProvider('ggs', {
      triggerCharacters: ['"', '.', '/'],
      provideCompletionItems: function (model, position) {
        const word = model.getWordUntilPosition(position);
        const range = {
          startLineNumber: position.lineNumber, endLineNumber: position.lineNumber,
          startColumn: word.startColumn, endColumn: word.endColumn
        };
        const suggestions = [];
        KEYWORDS.forEach(function (k) {
          suggestions.push({
            label: k, kind: monaco.languages.CompletionItemKind.Keyword,
            insertText: k, range: range
          });
        });
        (symbolsCache || []).forEach(function (s) {
          suggestions.push({
            label: s.name,
            kind: monaco.languages.CompletionItemKind.Function,
            insertText: s.name + '($0)',
            insertTextRules: monaco.languages.CompletionItemInsertTextRule.InsertAsSnippet,
            detail: s.sig,
            documentation: s.doc,
            range: range
          });
        });
        const src = model.getValue();
        const seen = {};
        const re = /\b(?:let|const)\s+([A-Za-z_\u0080-\uffff][\w\u0080-\uffff]*)/g;
        let m;
        while ((m = re.exec(src))) {
          if (seen[m[1]]) continue;
          seen[m[1]] = 1;
          suggestions.push({
            label: m[1], kind: monaco.languages.CompletionItemKind.Variable,
            insertText: m[1], range: range
          });
        }
        const re2 = /\b(?:async\s+)?(?:func\s+)?([A-Za-z_\u0080-\uffff][\w\u0080-\uffff]*)\s*\(/g;
        while ((m = re2.exec(src))) {
          if (KEYWORDS.indexOf(m[1]) >= 0 || seen[m[1]]) continue;
          seen[m[1]] = 1;
          suggestions.push({
            label: m[1], kind: monaco.languages.CompletionItemKind.Function,
            insertText: m[1] + '($0)',
            insertTextRules: monaco.languages.CompletionItemInsertTextRule.InsertAsSnippet,
            range: range
          });
        }
        return { suggestions: suggestions };
      }
    });

    monaco.languages.registerHoverProvider('ggs', {
      provideHover: function (model, position) {
        const w = model.getWordAtPosition(position);
        if (!w) return null;
        const s = (symbolsCache || []).filter(function (x) { return x.name === w.word; })[0];
        if (!s) return null;
        return {
          range: new monaco.Range(position.lineNumber, w.startColumn, position.lineNumber, w.endColumn),
          contents: [{ value: '**' + s.sig + '**' }, { value: s.doc || '' }]
        };
      }
    });

    monaco.editor.defineTheme('ggs-dark', {
      base: 'vs-dark',
      inherit: true,
      rules: [
        { token: 'keyword', foreground: '7aa2f7', fontStyle: 'bold' },
        { token: 'identifier', foreground: 'dfe5f0' },
        { token: 'number', foreground: 'e0a13c' },
        { token: 'string', foreground: '86c98a' },
        { token: 'comment', foreground: '5f6b7f', fontStyle: 'italic' },
        { token: 'operator', foreground: 'a9b6cc' },
        { token: 'delimiter', foreground: 'a9b6cc' }
      ],
      colors: {
        'editor.background': '#16181d',
        'editor.foreground': '#dfe5f0',
        'editorLineNumber.foreground': '#4a5160',
        'editorLineNumber.activeForeground': '#9aa4b8',
        'editor.selectionBackground': '#2f4a7a',
        'editor.lineHighlightBackground': '#1c2027',
        'editorCursor.foreground': '#6ea8ff',
        'editorIndentGuide.background1': '#232833',
        'editorWidget.background': '#1d2027',
        'editorSuggestWidget.background': '#1d2027',
        'editorSuggestWidget.selectedBackground': '#2c3446',
        'editorError.foreground': '#ef6b6b',
        'scrollbarSlider.background': '#3a415088'
      }
    });
  }

  /* ---------------- 实例 ---------------- */
  function CodeEditor(host, opts) {
    this.host = host;
    this.opts = opts || {};
    this.editor = null;
    this.suppress = false;
    this._pendingValue = '';
    const self = this;
    load().then(function (monaco) {
      self.editor = monaco.editor.create(host, {
        value: self._pendingValue,
        language: 'ggs',
        theme: 'ggs-dark',
        automaticLayout: true,
        fontSize: 13,
        lineHeight: 21,
        fontFamily: '"Cascadia Mono", Consolas, "Microsoft YaHei", monospace',
        minimap: { enabled: false },
        scrollBeyondLastLine: false,
        renderLineHighlight: 'line',
        tabSize: 4,
        insertSpaces: true,
        wordWrap: 'off',
        smoothScrolling: true,
        cursorBlinking: 'phase',
        padding: { top: 8 },
        suggestOnTriggerCharacters: true,
        quickSuggestions: { other: true, comments: false, strings: false },
        scrollbar: { verticalScrollbarSize: 10, horizontalScrollbarSize: 10 }
      });
      self.editor.onDidChangeModelContent(function () {
        if (self.suppress) return;
        if (self.opts.onChange) self.opts.onChange(self.editor.getValue());
      });
      self.editor.onDidChangeCursorPosition(function (e) {
        if (self.opts.onCursor) self.opts.onCursor(e.position.lineNumber, e.position.column);
      });
      self.editor.addCommand(monaco.KeyMod.CtrlCmd | monaco.KeyCode.KeyS, function () {
        if (self.opts.onSave) self.opts.onSave();
      });
      self.editor.addCommand(monaco.KeyMod.CtrlCmd | monaco.KeyCode.Enter, function () {
        if (self.opts.onRun) self.opts.onRun();
      });
      self.editor.addCommand(monaco.KeyCode.F5, function () {
        if (self.opts.onRun) self.opts.onRun();
      });
      if (self._pendingValue && self.editor.getValue() !== self._pendingValue) {
        self.suppress = true;
        self.editor.setValue(self._pendingValue);
        self.suppress = false;
      }
      if (self.opts.onReady) self.opts.onReady(self);
    }).catch(function (e) {
      host.innerHTML = '<div style="padding:20px;color:#ef6b6b">代码编辑器加载失败：' +
        (e && e.message ? e.message : e) + '</div>';
    });
  }

  CodeEditor.prototype.getValue = function () {
    return this.editor ? this.editor.getValue() : this._pendingValue;
  };
  CodeEditor.prototype.setValue = function (v, silent) {
    this._pendingValue = v;
    if (!this.editor) return;
    if (this.editor.getValue() === v) return;
    this.suppress = !!silent;
    this.editor.setValue(v);
    this.suppress = false;
  };
  CodeEditor.prototype.setErrorLine = function (line) {
    if (!this.editor || !monacoRef) return;
    const model = this.editor.getModel();
    if (!model) return;
    if (!line) {
      monacoRef.editor.setModelMarkers(model, 'ggs', []);
      return;
    }
    monacoRef.editor.setModelMarkers(model, 'ggs', [{
      severity: monacoRef.MarkerSeverity.Error,
      message: '这一行有问题',
      startLineNumber: line, startColumn: 1,
      endLineNumber: line, endColumn: 200
    }]);
  };
  CodeEditor.prototype.focus = function () { if (this.editor) this.editor.focus(); };
  CodeEditor.prototype.insert = function (text) {
    if (!this.editor) return;
    const sel = this.editor.getSelection();
    this.editor.executeEdits('ggs', [{ range: sel, text: text, forceMoveMarkers: true }]);
    this.editor.focus();
  };
  CodeEditor.prototype.layout = function () { if (this.editor) this.editor.layout(); };
  CodeEditor.prototype.jumpTo = function (line) {
    if (!this.editor) return;
    this.editor.revealLineInCenter(line);
    this.editor.setPosition({ lineNumber: line, column: 1 });
    this.editor.focus();
  };

  global.GGSCode = {
    create: function (host, opts) { return new CodeEditor(host, opts); },
    setSymbols: function (list) { symbolsCache = list || []; },
    load: load
  };
})(window);
