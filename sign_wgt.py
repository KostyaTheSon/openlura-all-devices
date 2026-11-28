import sys, zipfile, hashlib, base64
from pathlib import Path
from cryptography.hazmat.primitives.serialization import pkcs12, Encoding
from cryptography.hazmat.primitives import hashes
from cryptography.hazmat.primitives.asymmetric import padding
from lxml import etree

W3 = "http://www.w3.org"
NS_DS = f"{W3}/2000/09/xmldsig#"
NS_DSP = f"{W3}/2009/xmldsig-properties"
ALG_C14N = f"{W3}/TR/2001/REC-xml-c14n-20010315"
ALG_RSA = f"{W3}/2001/04/xmldsig-more#rsa-sha256"
ALG_SHA = f"{W3}/2001/04/xmlenc#sha256"
URI_PROF = f"{W3}/ns/widgets-digsig#profile"
URI_ROLE = f"{W3}/ns/widgets-digsig#role-"
NSMAP = {None: NS_DS}

def b64(data: bytes) -> str:
    return base64.b64encode(data).decode("ascii")

def sha256_b64(data: bytes) -> str:
    return b64(hashlib.sha256(data).digest())

def c14n(elem) -> bytes:
    return etree.tostring(elem, method="c14n", exclusive=False, with_comments=False)

def load_p12(path: str):
    key, cert, add_certs = pkcs12.load_key_and_certificates(Path(path).read_bytes(), None)
    return key, [cert] + (list(add_certs) if add_certs else [])

def build_signature(files: dict[str, bytes], key, chain: list, role: str, sig_id: str) -> bytes:
    signed_info = etree.Element(f"{{{NS_DS}}}SignedInfo", nsmap=NSMAP)
    etree.SubElement(signed_info, f"{{{NS_DS}}}CanonicalizationMethod", Algorithm=ALG_C14N)
    etree.SubElement(signed_info, f"{{{NS_DS}}}SignatureMethod", Algorithm=ALG_RSA)

    for rel_path in sorted(files.keys()):
        ref = etree.SubElement(signed_info, f"{{{NS_DS}}}Reference", URI=rel_path)
        etree.SubElement(ref, f"{{{NS_DS}}}DigestMethod", Algorithm=ALG_SHA)
        etree.SubElement(ref, f"{{{NS_DS}}}DigestValue").text = sha256_b64(files[rel_path])

    obj = etree.Element(f"{{{NS_DS}}}Object", Id="prop", nsmap=NSMAP)
    sig_props = etree.SubElement(obj, f"{{{NS_DS}}}SignatureProperties")

    p_prof = etree.SubElement(sig_props, f"{{{NS_DS}}}SignatureProperty", Id="profile", Target=f"#{sig_id}")
    etree.SubElement(p_prof, f"{{{NS_DSP}}}Profile", URI=URI_PROF, nsmap={"dsp": NS_DSP})

    p_role = etree.SubElement(sig_props, f"{{{NS_DS}}}SignatureProperty", Id="role", Target=f"#{sig_id}")
    etree.SubElement(p_role, f"{{{NS_DSP}}}Role", URI=f"{URI_ROLE}{role}", nsmap={"dsp": NS_DSP})

    p_id = etree.SubElement(sig_props, f"{{{NS_DS}}}SignatureProperty", Id="identifier", Target=f"#{sig_id}")
    etree.SubElement(p_id, f"{{{NS_DSP}}}Identifier", nsmap={"dsp": NS_DSP}).text = ""

    ref_obj = etree.SubElement(signed_info, f"{{{NS_DS}}}Reference", URI="#prop")
    tr = etree.SubElement(ref_obj, f"{{{NS_DS}}}Transforms")
    etree.SubElement(tr, f"{{{NS_DS}}}Transform", Algorithm=ALG_C14N)
    etree.SubElement(ref_obj, f"{{{NS_DS}}}DigestMethod", Algorithm=ALG_SHA)
    etree.SubElement(ref_obj, f"{{{NS_DS}}}DigestValue").text = sha256_b64(c14n(obj))

    sig_bytes = key.sign(c14n(signed_info), padding.PKCS1v15(), hashes.SHA256())

    root = etree.Element(f"{{{NS_DS}}}Signature", Id=sig_id, nsmap=NSMAP)
    root.append(signed_info)
    etree.SubElement(root, f"{{{NS_DS}}}SignatureValue").text = b64(sig_bytes)

    ki = etree.SubElement(root, f"{{{NS_DS}}}KeyInfo")
    x509 = etree.SubElement(ki, f"{{{NS_DS}}}X509Data")
    for c in chain:
        etree.SubElement(x509, f"{{{NS_DS}}}X509Certificate").text = b64(c.public_bytes(Encoding.DER))

    root.append(obj)
    return etree.tostring(root, xml_declaration=True, encoding="UTF-8", pretty_print=True)

def pack_wgt(src_dir: str, out_wgt: str, author_p12: str, dist_p12: str):
    src = Path(src_dir)
    files = {
        p.relative_to(src).as_posix(): p.read_bytes()
        for p in sorted(src.rglob("*"))
        if p.is_file() and p.name not in ("author-signature.xml", "signature1.xml")
    }
    a_key, a_chain = load_p12(author_p12)
    author_sig = build_signature(files, a_key, a_chain, "author", "AuthorSignature")

    dist_files = dict(files)
    dist_files["author-signature.xml"] = author_sig
    d_key, d_chain = load_p12(dist_p12)
    dist_sig = build_signature(dist_files, d_key, d_chain, "distributor", "DistributorSignature")

    with zipfile.ZipFile(out_wgt, "w", zipfile.ZIP_DEFLATED) as zf:
        for rel, content in sorted(files.items()):
            zf.writestr(rel, content)
        zf.writestr("author-signature.xml", author_sig)
        zf.writestr("signature1.xml", dist_sig)
    print(f"Packed & signed: {out_wgt} ({len(files) + 2} entries)")

if __name__ == "__main__":
    pack_wgt(sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4])
