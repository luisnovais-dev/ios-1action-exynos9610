// nac_v7_helper.rs: host-side NAC v7 (Absinthe) stamp mint for the GSA probe (fairplay-80).
// NOT part of the phone build: a host diagnostic, like gsa-probe-adi.cpp.
//
// Build (needs the apple-nac crate from ehmo/imsg, Apache-2.0 clean-room port of open-madrid,
// commit cloned at /private/tmp/imsg-review):
//   cp this file to <imsg>/crates/apple-nac/examples/nac_v7_helper.rs
//   cd <imsg> && cargo build --release -p apple-nac --example nac_v7_helper
//   cp target/release/examples/nac_v7_helper /private/tmp/nac_v7_helper
// Run through the probe:
//   GSA_PROBE_MME=1 GSA_PROBE_NAC_HELPER=/private/tmp/nac_v7_helper sh core/tools/gsa-srp-probe.sh <email> remote <server>
// Hardware fields are overridable by env (NAC_PROD, NAC_SERIAL, NAC_PUUID, NAC_OS, NAC_BOARD,
// NAC_MLB, NAC_DISKUUID, NAC_MAC, NAC_ROM) so the stamp can describe the SAME machine the
// anisette was minted for (the coherence axis the MME v2 checks).
// nac_v7_helper: host-side NAC v7 mint for the GSA probe (uses the apple-nac crate).
// usage: nac_v7_helper <client_info> [cert_blob_path]
// Prints: NAC_V7_B64=<base64 597B> and diagnostics on stderr.
use apple_nac::direct::{build_request, key_establishment, verify_cert_chain, NacHardwareConfig, NacRequestSecrets};
use apple_nac::sign::mint_v7;
use apple_nac::v7::parse_validation_v7;
use base64::Engine as _;
use std::process::Command;

fn curl(args: &[&str]) -> Result<Vec<u8>, String> {
    let out = Command::new("curl").args(args).output().map_err(|e| e.to_string())?;
    if !out.status.success() { return Err(format!("curl failed: {}", String::from_utf8_lossy(&out.stderr))); }
    Ok(out.stdout)
}

fn main() {
    let args: Vec<String> = std::env::args().collect();
    if args.len() < 2 { eprintln!("usage: nac_v7_helper <client_info> [cert_blob]"); std::process::exit(2); }
    let client_info = &args[1];
    // 1. cert chain: GET the plist (http), extract cert data, or use the file given
    let cert_blob: Vec<u8> = if args.len() > 2 {
        std::fs::read(&args[2]).expect("read cert blob")
    } else {
        let plist_bytes = curl(&["-s", "--max-time", "30", "-A", "com.apple.identityservicesd/1.0",
            "http://static.ess.apple.com/identity/validation/cert-1.0.plist"]).expect("fetch cert plist");
        // minimal plist data extract: find <key>cert</key> then <data>...</data>
        let text = String::from_utf8_lossy(&plist_bytes);
        let at = text.find("<key>cert</key>").expect("cert key");
        let d0 = text[at..].find("<data>").expect("data open") + at + 6;
        let d1 = text[d0..].find("</data>").expect("data close") + d0;
        let b64: String = text[d0..d1].chars().filter(|c| !c.is_whitespace()).collect();
        base64::engine::general_purpose::STANDARD.decode(b64).expect("decode cert data")
    };
    eprintln!("cert blob {} bytes", cert_blob.len());
    verify_cert_chain(&cert_blob).expect("verify cert chain");
    eprintln!("cert chain verified against Apple Root CA");
    // 2. request 338B + POST initializeValidation + key establishment + mint_v7
    let secrets = NacRequestSecrets::random();
    let request = build_request(&cert_blob, &secrets).expect("build request");
    eprintln!("request {} bytes", request.len());
    // plist with session-info-request data -> write xml manually
    let req_b64 = base64::engine::general_purpose::STANDARD.encode(&request);
    let body = format!("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n<plist version=\"1.0\"><dict><key>session-info-request</key><data>{}</data></dict></plist>", req_b64);
    let body_path = "/private/tmp/nac_req_body.plist";
    std::fs::write(body_path, body).expect("write body");
    let resp = curl(&["-s", "--max-time", "40", "-X", "POST", "-A", "com.apple.identityservicesd/1.0",
        "-H", "Content-Type: application/x-apple-plist",
        "--data-binary", &format!("@{body_path}"),
        "https://identity.ess.apple.com/WebObjects/TDIdentityService.woa/wa/initializeValidation"]).expect("initializeValidation");
    eprintln!("initializeValidation response {} bytes", resp.len());
    let rtext = String::from_utf8_lossy(&resp);
    // session-info <data> in response
    let si_b64 = if let Some(at) = rtext.find("<key>session-info</key>") {
        let d0 = rtext[at..].find("<data>").expect("si open") + at + 6;
        let d1 = rtext[d0..].find("</data>").expect("si close") + d0;
        rtext[d0..d1].chars().filter(|c| !c.is_whitespace()).collect::<String>()
    } else { panic!("no session-info in response: {}", &rtext[..rtext.len().min(300)]); };
    let session_info = base64::engine::general_purpose::STANDARD.decode(si_b64).expect("decode si");
    eprintln!("session-info {} bytes", session_info.len());
    let est = key_establishment(&session_info, &secrets.inner_key).expect("key establishment");
    eprintln!("established payload {} bytes, trailing {} bytes", est.payload.len(), est.trailing.len());
    let body576 = &est.payload[2..578];
    let attestation78 = &est.trailing[1..79];
    // hardware: overridable by env so the stamp can carry the SAME machine the anisette has
    let env = |k: &str, d: &str| std::env::var(k).unwrap_or_else(|_| d.to_string());
    let hex = |k: &str, d: &str| {
        let v = std::env::var(k).unwrap_or_else(|_| d.to_string());
        (0..v.len()).step_by(2).map(|i| u8::from_str_radix(&v[i..i+2], 16).unwrap()).collect::<Vec<u8>>()
    };
    let mac_hex = hex("NAC_MAC", "021122334455");
    let rom = hex("NAC_ROM", "021122334455");
    let hw = NacHardwareConfig {
        product_name: env("NAC_PROD", "MacBookPro13,3").into_bytes(),
        mac_address: mac_hex.clone().try_into().unwrap_or([2, 17, 34, 51, 68, 85]),
        platform_serial: env("NAC_SERIAL", "C02SYNTH0000").into_bytes(),
        platform_uuid: env("NAC_PUUID", "11111111-2222-4333-8444-555555555555").into_bytes(),
        root_disk_uuid: env("NAC_DISKUUID", "AAAAAAAA-BBBB-4CCC-8DDD-EEEEEEEEEEEE").into_bytes(),
        board_id: env("NAC_BOARD", "Mac-TESTBOARD01").into_bytes(),
        os_build: env("NAC_OS", "16G29").into_bytes(),
        rom: rom.clone(),
        mlb: env("NAC_MLB", "C02123456789ABCDE").into_bytes(),
        serial_enc: vec![1, 2, 3, 4],
        platform_uuid_enc: vec![5, 6, 7, 8],
        root_disk_uuid_enc: vec![9, 10, 11, 12],
        rom_enc: vec![13, 14, 15, 16],
        mlb_enc: vec![17, 18, 19, 20],
    };
    let (session, pad) = hw.signing_material().expect("signing material");
    let rand16 = [0x33u8; 16];
    let vd = mint_v7(attestation78, client_info.as_bytes(), &session, &pad, &rand16, body576).expect("mint_v7");
    parse_validation_v7(&vd).expect("parse v7");
    eprintln!("v7 {} bytes; client-info embedded {}", vd.len(), client_info.len());
    println!("NAC_V7_B64={}", base64::engine::general_purpose::STANDARD.encode(&vd));
    println!("NAC_V7_LEN={}", vd.len());
}
