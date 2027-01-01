#ifndef MARKDOWN2HTML_SAFE_H
#define MARKDOWN2HTML_SAFE_H

#include <wx/string.h>

/**
 * Convert markdown from an untrusted source.
 *
 * HTML in the input is shown as text, images are left out and only links with a known safe scheme
 * are kept.  Also understands fenced code blocks and bare links.
 */
void ConvertUntrustedMarkdown2Html( const wxString& aMarkdownInput, wxString& aHtmlOutput );

#endif // MARKDOWN2HTML_SAFE_H
