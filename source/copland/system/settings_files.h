/* ---------------------------------------------------------------------------------------------------
 * settings_files.h: the file calls that shutdown_state.h and documents_folder.h share.
 *
 * The includer declares the Toolbox types first: OSErr, Boolean, FSSpec (with the member vRefNum), and the
 * constants noErr, fnfErr, dupFNErr, fsRdPerm, fsRdWrPerm, kOnSystemDisk and FOURCC, as panel_kit.h does
 * (a host test declares its own and gives the calls).
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_SETTINGS_FILES_H
#define COPLAND_SETTINGS_FILES_H

#ifndef COPLAND_PANEL_KIT_TOOLBOX_H
extern OSErr FindFolder(int16_t vRefNum, uint32_t folderType, Boolean createFolder, int16_t *foundVRefNum,
                        int32_t *foundDirID);
extern OSErr FSMakeFSSpec(int16_t vRefNum, int32_t dirID, const uint8_t *fileName, FSSpec *spec);
extern OSErr FSpCreate(const FSSpec *spec, uint32_t creator, uint32_t fileType, int16_t scriptTag);
extern OSErr FSpOpenDF(const FSSpec *spec, int8_t permission, int16_t *refNum);
extern OSErr FSRead(int16_t refNum, int32_t *count, void *buffer);
extern OSErr FSWrite(int16_t refNum, int32_t *count, const void *buffer);
extern OSErr SetEOF(int16_t refNum, int32_t logEOF);
extern OSErr FSClose(int16_t refNum);
extern OSErr FlushVol(const uint8_t *volName, int16_t vRefNum);
#endif

/* The spec of `name` in the Preferences folder of the start disk. noErr: the file is there; fnfErr: it is
 * not, and the spec can make it. */
static inline OSErr sf_spec(const char *name, FSSpec *spec, Boolean createFolder)
{
    int16_t vref;
    int32_t dir;
    OSErr err = FindFolder(kOnSystemDisk, FOURCC('p', 'r', 'e', 'f'), createFolder, &vref, &dir);
    if (err != noErr)
        return err == fnfErr ? (OSErr)-1 : err; /* no folder is not "no file" */
    return FSMakeFSSpec(vref, dir, (const uint8_t *)name, spec);
}

/* Up to `size` bytes of the file into out; the number read, 0 without a file or after a failed read. */
static inline int32_t sf_read(const char *name, char *out, int32_t size)
{
    FSSpec spec;
    int16_t ref;
    int32_t n = 0;
    OSErr err;
    if (sf_spec(name, &spec, 0) != noErr || FSpOpenDF(&spec, fsRdPerm, &ref) != noErr)
        return 0;
    n = size;
    err = FSRead(ref, &n, out);
    if (err != noErr && err != -39) /* end of file is how a short file is reported */
        n = 0;
    (void)FSClose(ref);
    return n;
}

/* A file with the name, made if it is not there. noErr, or why not; spec is set on noErr. */
static inline OSErr sf_make(const char *name, FSSpec *spec)
{
    OSErr err = sf_spec(name, spec, 1);
    if (err == noErr)
        return noErr;
    if (err != fnfErr)
        return err;
    err = FSpCreate(spec, FOURCC('t', 't', 'x', 't'), FOURCC('T', 'E', 'X', 'T'), 0);
    return err == dupFNErr ? noErr : err;
}

/* Replaces the file's text and writes the volume out; 1 when all of it was written. */
static inline int sf_write(const char *name, const char *text, int32_t n)
{
    FSSpec spec;
    int16_t ref;
    int32_t count = n;
    int ok;
    if (sf_make(name, &spec) != noErr || FSpOpenDF(&spec, fsRdWrPerm, &ref) != noErr)
        return 0;
    ok = SetEOF(ref, 0) == noErr && FSWrite(ref, &count, text) == noErr && count == n;
    ok = FSClose(ref) == noErr && ok;
    return FlushVol(0, spec.vRefNum) == noErr && ok;
}

#endif /* COPLAND_SETTINGS_FILES_H */
