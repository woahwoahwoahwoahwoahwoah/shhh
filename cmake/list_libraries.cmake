file(GLOB libraries LIST_DIRECTORIES false RELATIVE "${FOLDER}" "${FOLDER}/*.dll")
list(SORT libraries)
set(rows)
foreach(name IN LISTS libraries)
    string(APPEND rows "  <file name=\"${name}\"/>\n")
endforeach()
file(WRITE "${FOLDER}/app.manifest" "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>
<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">
  <assemblyIdentity type=\"win32\" name=\"app\" version=\"1.0.0.0\" processorArchitecture=\"amd64\"/>
${rows}</assembly>
")
