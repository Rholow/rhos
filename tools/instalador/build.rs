// Ícone e manifesto (pede administrador: apagar e particionar o cartão exige) no .exe do Windows.
fn main() {
    if std::env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("windows") {
        embed_resource::compile("instalador.rc", embed_resource::NONE);
    }
}
