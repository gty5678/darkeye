"""Build the IBM Plex download from the six installed Homebrew casks.

Run with python3 tools/package_plex_fonts.py on macOS. No network access needed.
"""

from pathlib import Path
from subprocess import check_output
from zipfile import ZIP_DEFLATED, ZipFile


def main():
    casks = Path(check_output(["brew", "--caskroom"], text=True).strip())
    fonts = Path.home() / "Library" / "Fonts"
    output = Path(__file__).resolve().parents[1] / "out" / "data" / "fonts" / "IBM-Plex.zip"
    files = {}
    for family in ("Sans", "SansSC", "SansTC", "SansJP", "SansKR", "Mono"):
        package = "ibm-plex-" + family.replace("Sans", "Sans-").rstrip("-").lower()
        licenses = list((casks / f"font-{package}").glob(f"*/{package}/LICENSE.txt"))
        if len(licenses) != 1:
            raise RuntimeError(f"Expected one installed license for {package}, found {licenses}")
        files[f"licenses/{package}/LICENSE.txt"] = licenses[0].read_bytes()
        for weight in ("Regular", "Bold"):
            name = f"IBMPlex{family}-{weight}.otf"
            files[f"IBM-Plex/{name}"] = (fonts / name).read_bytes()

    output.parent.mkdir(parents=True, exist_ok=True)
    with ZipFile(output, "w", compression=ZIP_DEFLATED, compresslevel=9) as archive:
        for name, data in files.items():
            archive.writestr(name, data)
    print(f"{output} ({output.stat().st_size / 1e6:.2f} MB)")


if __name__ == "__main__":
    main()
