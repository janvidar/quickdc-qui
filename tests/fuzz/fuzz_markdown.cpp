/* A message or a post as somebody wrote it, parsed and laid out. */
#include <QGuiApplication>
#include <QTextDocument>

#include "gui/markdown.h"
#include "gui/richtext.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* d, size_t n)
{
	static int argc = 1;
	static char name[] = "fuzz_markdown";
	static char* argv[] = { name, nullptr };
	static QGuiApplication application(argc, argv);

	const QString text = QString::fromUtf8(reinterpret_cast<const char*>(d), qsizetype(n));
	Qdc::Markdown::toCanonicalHtml(Qdc::Markdown::parse(text));
	Qdc::RichText::RenderOptions options;
	options.fontPointSize = 10;
	Qdc::RichText::renderMarkdown(text, options);
	Qdc::RichText::toPlainText(text);
	Qdc::RichText::displayText(text);
	return 0;
}
