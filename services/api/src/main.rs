use anyhow::{Context, Result};
use clap::Parser;
use foreshock_api::db::Db;
use foreshock_api::notify::{defaults, parse_topics, Ntfy, Topic, Watcher};
use foreshock_api::routes::{api, fill, now_us};
use foreshock_api::status::{cards, Lang, Profile};
use std::collections::HashSet;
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
    #[arg(
        long,
        env = "FORESHOCK_PROFILE",
        default_value = "business",
        help = "status page for a home (plain) or a business (scores and detail)"
    )]
    profile: Profile,
    #[arg(
        long,
        env = "FORESHOCK_NTFY_URL",
        help = "ntfy topic to push notifications to, e.g. https://ntfy.sh/my-topic; off when unset"
    )]
    ntfy_url: Option<String>,
    #[arg(long, env = "FORESHOCK_NTFY_TOKEN", hide_env_values = true)]
    ntfy_token: Option<String>,
    #[arg(
        long,
        env = "FORESHOCK_NOTIFY",
        help = "comma list of instability, power, voltage, gap, silent; default from the profile"
    )]
    notify: Option<String>,
    #[arg(long, env = "FORESHOCK_NOTIFY_LANG", default_value = "en")]
    notify_lang: Lang,
}

async fn watch(db: Arc<Db>, profile: Profile, ntfy: Ntfy, topics: HashSet<Topic>, lang: Lang) {
    let mut w = Watcher::default();
    let mut tick = tokio::time::interval(std::time::Duration::from_secs(10));
    loop {
        tick.tick().await;
        let round = async {
            let (sources, latest) = (db.sources().await?, db.latest().await?);
            let mut c = cards(&sources, &latest, now_us());
            fill(&db, profile, &latest, &mut c).await?;
            anyhow::Ok(w.step(&c, lang, &topics))
        };
        match round.await {
            Ok(notices) => {
                for n in notices {
                    if let Err(e) = ntfy.send(&n).await {
                        eprintln!("api: notification not sent: {e:#}");
                    }
                }
            }
            Err(e) => eprintln!("api: notifications: {e:#}"),
        }
    }
}

#[tokio::main]
async fn main() -> Result<()> {
    let a = Args::parse();
    let db = Arc::new(Db::connect(&a.db).await?);
    if let Some(url) = &a.ntfy_url {
        let ntfy = Ntfy::new(url, a.ntfy_token.clone()).map_err(anyhow::Error::msg)?;
        let topics = match &a.notify {
            Some(list) => parse_topics(list).map_err(anyhow::Error::msg)?,
            None => defaults(a.profile),
        };
        eprintln!("api: notifications on");
        tokio::spawn(watch(db.clone(), a.profile, ntfy, topics, a.notify_lang));
    }
    let mut app = api(db, a.profile);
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
