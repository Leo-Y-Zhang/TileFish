#!/usr/bin/env python3
"""The software list (SPDX 2.3, JSON) of a release: every file in the downloads, with its SHA-256
and its licence, and what the Linux and Windows programs have built in.

    software_list.py NAME ARCHIVE.zip... > NAME.spdx.json
"""
import hashlib
import json
import os
import re
import sys
import time
import zipfile

LICENCE = {  # files that are not under Tilefish's own licence (LEXICONS.md)
    "ENABLE.txt": ("LicenseRef-Public-Domain", "NONE"),
    "OXENDICT.txt": ("LicenseRef-ESDB", "the copyright notice is at the top of the file"),
    "CEL.txt": ("MIT", "the copyright notice is at the top of the file"),
}
OWN = ("GPL-3.0-or-later", "the Tilefish project")
BUILT_IN = {  # what a program holds besides Tilefish
    "linux": ("glibc and libstdc++, linked statically", "LGPL-2.1-or-later AND (GPL-3.0-or-later WITH GCC-exception-3.1)"),
    "windows": ("Microsoft Visual C++ runtime, linked statically", "NOASSERTION"),
}


def package(key, name, licence, **more):
    return {"SPDXID": "SPDXRef-" + key, "name": name, "downloadLocation": "NOASSERTION", "filesAnalyzed": False,
            "licenseConcluded": "NOASSERTION", "licenseDeclared": licence, "copyrightText": "NOASSERTION", **more}


def software_list(name, archives, repo, commit, created):
    packages, files, links = [], [], []

    def link(a, kind, b):
        links.append({"spdxElementId": "SPDXRef-" + a, "relationshipType": kind, "relatedSpdxElement": "SPDXRef-" + b})

    for path in archives:
        archive = os.path.basename(path)
        key = re.sub(r"[^A-Za-z0-9.-]", "-", archive)
        with open(path, "rb") as f:
            digest = hashlib.sha256(f.read()).hexdigest()
        packages.append(package(key, archive, OWN[0] + " AND MIT AND LicenseRef-ESDB AND LicenseRef-Public-Domain", versionInfo=commit,
                                checksums=[{"algorithm": "SHA256", "checksumValue": digest}]))
        link("DOCUMENT", "DESCRIBES", key)
        for system, (what, licence) in BUILT_IN.items():
            if "-%s-" % system in archive:
                packages.append(package(key + "-runtime", what, licence))
                link(key, "CONTAINS", key + "-runtime")
        with zipfile.ZipFile(path) as z:
            for n, entry in enumerate(sorted(i.filename for i in z.infolist() if not i.is_dir())):
                data = z.read(entry)
                licence, holder = LICENCE.get(entry.rsplit("/", 1)[-1], OWN)
                files.append({"SPDXID": "SPDXRef-%s-%d" % (key, n), "fileName": "./" + entry,
                              "checksums": [{"algorithm": a, "checksumValue": hashlib.new(a.lower(), data).hexdigest()}
                                            for a in ("SHA1", "SHA256")],
                              "licenseConcluded": licence, "licenseInfoInFiles": ["NOASSERTION"], "copyrightText": holder})
                link(key, "CONTAINS", "%s-%d" % (key, n))
    return {
        "spdxVersion": "SPDX-2.3", "dataLicense": "CC0-1.0", "SPDXID": "SPDXRef-DOCUMENT", "name": name,
        "documentNamespace": "https://github.com/%s/spdx/%s-%s" % (repo, name, commit),
        "creationInfo": {"created": created, "creators": ["Organization: Tilefish", "Tool: tools/release/software_list.py"]},
        "hasExtractedLicensingInfos": [
            {"licenseId": "LicenseRef-Public-Domain", "extractedText": "In the public domain (LEXICONS.md)."},
            {"licenseId": "LicenseRef-ESDB", "extractedText": "The notice of the English Speller Database, at the top of OXENDICT.txt."}],
        "packages": packages, "files": files, "relationships": links,
    }


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    json.dump(software_list(sys.argv[1], sys.argv[2:], os.environ.get("GITHUB_REPOSITORY", "TilefishDev/TileFish"),
                            os.environ.get("GITHUB_SHA", "unknown"), time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())),
              sys.stdout, indent=1)
    print()
