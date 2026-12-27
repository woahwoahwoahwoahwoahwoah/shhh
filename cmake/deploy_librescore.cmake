# Windows ZIP tools can change the names of localized READMEs, invalidating
# release.json. Omit only the optional translations, keeping runtime and licenses.
file(COPY "${BUNDLE}/" DESTINATION "${FOLDER}/librescore"
     REGEX "/node_modules/dl-librescore/docs(/|$)" EXCLUDE)
