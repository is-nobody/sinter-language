// source/vscode/server/server.ts
// Language server for Sinter: sends tokenizer and parser errors to the Problems panel
// https://github.com/is-nobody/sinter-language
// MIT license

import { fileURLToPath } from 'url';
import {
    createConnection,
    Diagnostic,
    DiagnosticSeverity,
    InitializeResult,
    ProposedFeatures,
    Range,
    TextDocumentSyncKind,
    TextDocuments,
} from 'vscode-languageserver/node';
import { TextDocument } from 'vscode-languageserver-textdocument';
import { checkSource, SinterDiagnostic } from './checker';

// delay after the last keystroke before checking, keeps typing responsive
const CHECK_DELAY_MS = 150;

const connection = createConnection(ProposedFeatures.all);   // protocol connection over stdio
const documents = new TextDocuments(TextDocument);           // tracks open documents and their text

// pending checks, one timer per document uri
const pendingChecks = new Map<string, NodeJS.Timeout>();

// converts one checker error into an lsp diagnostic (checker positions are 1-based)
function toDiagnostic(error: SinterDiagnostic): Diagnostic {
    const line = Math.max(0, error.line - 1);                // lsp lines start at 0
    const start = Math.max(0, error.column - 1);             // lsp characters start at 0
    const end = start + Math.max(1, error.length);           // at least one character wide
    return {
        severity: DiagnosticSeverity.Error,
        range: Range.create(line, start, line, end),
        message: error.message,
        source: 'sinter',
        code: error.kind,
    };
}

// runs the checker on one document and publishes its diagnostics
async function validate(document: TextDocument): Promise<void> {
    if (!document.uri.startsWith('file:')) return;            // only files on disk can be imported
    const filePath = fileURLToPath(document.uri);
    try {
        const errors = await checkSource(document.getText(), filePath);
        connection.sendDiagnostics({ uri: document.uri, diagnostics: errors.map(toDiagnostic) });
    } catch (error) {
        connection.console.error(`Sinter check failed for ${filePath}: ${String(error)}`);
        connection.sendDiagnostics({ uri: document.uri, diagnostics: [] });   // never show stale errors
    }
}

// restarts the delay for a document, so only the latest text is checked
function scheduleValidation(document: TextDocument): void {
    const pending = pendingChecks.get(document.uri);
    if (pending) clearTimeout(pending);                       // drop the older request
    pendingChecks.set(document.uri, setTimeout(() => {
        pendingChecks.delete(document.uri);
        void validate(document);
    }, CHECK_DELAY_MS));
}

connection.onInitialize((): InitializeResult => {
    return {
        capabilities: {
            textDocumentSync: TextDocumentSyncKind.Incremental,   // receive edits as changes
        },
    };
});

documents.onDidOpen((event) => scheduleValidation(event.document));
documents.onDidChangeContent((event) => scheduleValidation(event.document));

documents.onDidClose((event) => {
    const pending = pendingChecks.get(event.document.uri);
    if (pending) clearTimeout(pending);
    pendingChecks.delete(event.document.uri);
    connection.sendDiagnostics({ uri: event.document.uri, diagnostics: [] });   // clear the problems
});

documents.listen(connection);
connection.listen();
