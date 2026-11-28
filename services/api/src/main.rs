use anyhow::{Context, Result};
use clap::Parser;
use foreshock_api::db::Db;
use foreshock_api::routes::api;
use std::path::PathBuf;
use std::sync::Arc;
use tower_http::services::{ServeDir, ServeFile};

#[derive(Parser)]
#[command(about = "Serves sources, samples, scores and events to the dashboard")]
struct Args {
    #[arg(long, env = "FORESHOCK_API_LISTEN", default_value = "127.0.0.1:8080")]
    listen: String,
    #[arg(long, help = "built dashboard to serve at /, e.g. apps/dashboard/dist")]
    dashboard: Option<PathBuf>,
    #[arg(
        long,
        env = "FORESHOCK_DB",
        default_value = "host=localhost user=foreshock password=foreshock-dev dbname=foreshock"
    )]
    db: String,
}

#[tokio::main]
async fn main() -> Result<()> {
    let a = Args::parse();
    let mut app = api(Arc::new(Db::connect(&a.db).await?));
    if let Some(dir) = &a.dashboard {
        app = app.fallback_service(
            ServeDir::new(dir).not_found_service(ServeFile::new(dir.join("index.html"))),
        );
    }
    let listener = tokio::net::TcpListener::bind(&a.listen)
        .await
        .with_context(|| format!("cannot listen on {}", a.listen))?;
    eprintln!("api: http://{}", a.listen);
    axum::serve(listener, app)
        .with_graceful_shutdown(async {
            let _ = tokio::signal::ctrl_c().await;
        })
        .await?;
    Ok(())
}
