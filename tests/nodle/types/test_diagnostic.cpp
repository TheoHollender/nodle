#include <gtest/gtest.h>

#include <string>

#include "nodle/io/file.hpp"
#include "nodle/io/location.hpp"
#include "nodle/types/diagnostic.hpp"

using namespace nodle::types;
using nodle::io::SourceFile;
using nodle::io::SourceLocation;

namespace {

SourceLocation loc(std::uint32_t offset = 0, std::uint32_t length = 1) {
  static SourceFile::Ptr file =
      SourceFile::from_string("prog.nodle", "def f(x: Foo): int = 1");
  return SourceLocation(file, offset, length);
}

bool starts_with(const std::string &text, const std::string &prefix) {
  return text.rfind(prefix, 0) == 0;
}

} // namespace

TEST(Diagnostics, StartEmpty) {
  Diagnostics diagnostics;
  EXPECT_TRUE(diagnostics.all().empty());
  EXPECT_EQ(diagnostics.error_count(), 0u);
  EXPECT_FALSE(diagnostics.has_errors());
}

TEST(Diagnostics, KeepTheReportOrder) {
  Diagnostics diagnostics;
  diagnostics.warning(loc(), "first");
  diagnostics.error(loc(), "second");
  diagnostics.warning(loc(), "third");

  ASSERT_EQ(diagnostics.all().size(), 3u);
  EXPECT_EQ(diagnostics.all()[0].message, "first");
  EXPECT_EQ(diagnostics.all()[0].severity, Severity::Warning);
  EXPECT_EQ(diagnostics.all()[1].message, "second");
  EXPECT_EQ(diagnostics.all()[1].severity, Severity::Error);
  EXPECT_EQ(diagnostics.all()[2].message, "third");
}

TEST(Diagnostics, OnlyErrorsAreCounted) {
  Diagnostics diagnostics;
  diagnostics.warning(loc(), "unchecked");
  EXPECT_FALSE(diagnostics.has_errors());

  diagnostics.error(loc(), "unknown name");
  diagnostics.error(loc(), "duplicate");
  EXPECT_EQ(diagnostics.error_count(), 2u);
  EXPECT_TRUE(diagnostics.has_errors());
}

TEST(Diagnostics, KeepTheirLocation) {
  Diagnostics diagnostics;
  diagnostics.error(loc(9, 3), "unknown name `Foo`");
  EXPECT_EQ(diagnostics.all()[0].location.text(), "Foo");
}

TEST(DiagnosticPrinter, SeverityAndMessageThenTheLocation) {
  SourceLocation foo = loc(9, 3);
  std::string error = to_string({Severity::Error, foo, "unknown name `Foo`"});
  EXPECT_TRUE(starts_with(error, "error: unknown name `Foo`\n"));
  EXPECT_EQ(error,
            "error: unknown name `Foo`\n" + foo.as_debug_string() + "\n");

  std::string warning = to_string({Severity::Warning, foo, "unchecked"});
  EXPECT_TRUE(starts_with(warning, "warning: unchecked\n"));
}

TEST(DiagnosticPrinter, ThePrintedLocationNamesTheFile) {
  std::string error = to_string({Severity::Error, loc(9, 3), "message"});
  EXPECT_NE(error.find("prog.nodle:1:10"), std::string::npos);
}

TEST(DiagnosticPrinter, TheNotesFollowTheLocation) {
  SourceLocation foo = loc(9, 3);
  Diagnostics diagnostics;
  diagnostics.error(foo, "goal not established: P",
                    {"note: in this context:", "    x: int"});

  EXPECT_EQ(to_string(diagnostics.all()[0]),
            "error: goal not established: P\n" + foo.as_debug_string() +
                "\nnote: in this context:\n    x: int\n");
}
