// Built with LLVM's own flags (no exceptions of its own, C++17), apart from the rest.
#include "gamecode_build.h"

#include <mutex>

#include <clang/Basic/DiagnosticOptions.h>
#include <clang/CodeGen/CodeGenAction.h>
#include <clang/Frontend/CompilerInstance.h>
#include <clang/Frontend/TextDiagnosticPrinter.h>
#include <clang/Lex/PreprocessorOptions.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/Support/MemoryBuffer.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Support/raw_ostream.h>

// make-embedded.sh: the headers of ReXGlue and the C++ library as one text, and the compiler's arguments by line
extern "C" const char eden_prelude[], eden_prelude_end[], eden_arguments[], eden_arguments_end[];

namespace eden {

std::string CompileGame(const GameSource& source, std::vector<char>& object) {
  static std::once_flag once;
  std::call_once(once, [] {
    LLVMInitializeX86TargetInfo();
    LLVMInitializeX86Target();
    LLVMInitializeX86TargetMC();
    LLVMInitializeX86AsmPrinter();
    LLVMInitializeX86AsmParser();
  });
  std::vector<std::string> arguments;
  for (const char* p = eden_arguments; p < eden_arguments_end;) {
    const char* end = p;
    while (end < eden_arguments_end && *end != '\n') ++end;
    if (end != p) arguments.emplace_back(p, end);
    p = end + 1;
  }
  const std::string path = "/game/" + source.name + ".cpp";
  arguments.insert(arguments.end(), {"-main-file-name", source.name + ".cpp", "-x", "c++", path});
  std::vector<const char*> raw;
  for (const std::string& argument : arguments) raw.push_back(argument.c_str());
  std::string messages;
  llvm::raw_string_ostream out(messages);
  auto options = llvm::makeIntrusiveRefCnt<clang::DiagnosticOptions>();
  clang::CompilerInstance compiler;
  compiler.createDiagnostics(new clang::TextDiagnosticPrinter(out, options.get()));
  auto invocation = std::make_shared<clang::CompilerInvocation>();
  if (!clang::CompilerInvocation::CreateFromArgs(*invocation, raw, compiler.getDiagnostics())) return source.name + ": " + out.str();
  compiler.setInvocation(invocation);
  compiler.createDiagnostics(new clang::TextDiagnosticPrinter(out, &invocation->getDiagnosticOpts()));
  // The program goes on after each file, so everything is freed.
  invocation->getFrontendOpts().DisableFree = false;
  invocation->getCodeGenOpts().DisableFree = false;
  // The prelude is a file of its own, so that it can be a system header, as most of it was.
  const std::string prelude = "/game/prelude.h", text = "#include \"" + prelude + "\"\n" + source.text;
  std::string headers = "#pragma clang system_header\n";
  headers.append(eden_prelude, eden_prelude_end);
  auto& files = invocation->getPreprocessorOpts();
  files.addRemappedFile(prelude, llvm::MemoryBuffer::getMemBufferCopy(headers, prelude).release());
  files.addRemappedFile(path, llvm::MemoryBuffer::getMemBufferCopy(text, path).release());
  llvm::SmallVector<char, 0> data;
  compiler.setOutputStream(std::make_unique<llvm::raw_svector_ostream>(data));
  llvm::LLVMContext context;
  clang::EmitObjAction action(&context);
  if (!compiler.ExecuteAction(action) || data.empty()) return source.name + ": " + out.str().substr(0, 600);
  object.assign(data.begin(), data.end());
  return {};
}

}  // namespace eden
