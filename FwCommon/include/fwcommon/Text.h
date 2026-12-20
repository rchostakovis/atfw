#pragma once

#include <string>
#include <string_view>

namespace fw {

std::string ToUtf8(std::wstring_view text);
std::wstring FromUtf8(std::string_view text);

// Expande %VARIÁVEIS% de ambiente (ex.: %SystemRoot%, %ProgramFiles%).
std::wstring ExpandEnv(const std::wstring& text);

bool FileExists(const std::wstring& path);

// Chave de comparação de um caminho de programa: sem aspas e espaços nas pontas, com
// %VARIÁVEIS% expandidas, "/" trocada por "\\" e em minúsculas (como a WFP informa nos
// eventos). Vazio se não sobrar nada.
std::wstring ProgramKey(const std::wstring& path);

// Grafia real de um caminho existente ("c:\\program files\\x.exe" -> "C:\\Program Files\\x.exe"),
// pelo nome que o sistema de arquivos guarda. Só troca maiúsculas/minúsculas: se o arquivo não
// existir ou o caminho final for outro (junção, link simbólico), devolve o caminho recebido.
std::wstring ActualCasePath(const std::wstring& path);

}  // namespace fw
