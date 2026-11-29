// @spec PF-UNITY-EDITOR
using System;
using System.Net.Http;
using System.Net.Http.Headers;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using UnityEngine;

namespace Ludiars.Praeforma.Editor
{
    internal sealed class SceneRequirementsApi
    {
        private readonly EditorEndpoint settings;
        private readonly string path;

        public SceneRequirementsApi(EditorEndpoint settings, string projectId, string sceneGuid)
        {
            this.settings = settings;
            path = "/api/projects/" + Uri.EscapeDataString(projectId) + "/unity-scene-specs/" + Uri.EscapeDataString(sceneGuid);
        }

        public Task<SceneRequirementsPage> Read(int offset, CancellationToken cancel)
            => Send<SceneRequirementsPage>(HttpMethod.Get, "?limit=50&offset=" + offset, null, cancel);

        public Task<SceneBindingResult> Bind(string id, string scenePath, CancellationToken cancel)
            => Send<SceneBindingResult>(HttpMethod.Put, "/" + Uri.EscapeDataString(id),
                new SceneBindingInput { scenePath = scenePath }, cancel);

        public Task<SceneBindingResult> Unbind(string id, CancellationToken cancel)
            => Send<SceneBindingResult>(HttpMethod.Delete, "/" + Uri.EscapeDataString(id), null, cancel);

        private async Task<T> Send<T>(HttpMethod method, string suffix, object body, CancellationToken cancel) where T : class
        {
            var uri = new Uri(settings.Url + path + suffix);
            using (var handler = new HttpClientHandler { AllowAutoRedirect = false, UseProxy = !uri.IsLoopback })
            using (var client = new HttpClient(handler, disposeHandler: false) { Timeout = TimeSpan.FromSeconds(15) })
            using (var request = new HttpRequestMessage(method, uri))
            {
                request.Headers.Accept.Add(new MediaTypeWithQualityHeaderValue("application/json"));
                if (!string.IsNullOrEmpty(settings.Token))
                    request.Headers.Authorization = new AuthenticationHeaderValue("Bearer", settings.Token);
                // Native Unity HTTP must supply the same origin check that the browser supplies for writes.
                if (method != HttpMethod.Get)
                    request.Headers.TryAddWithoutValidation("Origin", uri.GetLeftPart(UriPartial.Authority));
                if (body != null)
                    request.Content = new StringContent(JsonUtility.ToJson(body), Encoding.UTF8, "application/json");

                using (var response = await client.SendAsync(request, cancel))
                {
                    if (!response.IsSuccessStatusCode)
                        throw new InvalidOperationException("Pf HTTP " + (int)response.StatusCode);
                    cancel.ThrowIfCancellationRequested();
                    var result = JsonUtility.FromJson<T>(await response.Content.ReadAsStringAsync());
                    return result ?? throw new InvalidOperationException("Pf returned an empty response.");
                }
            }
        }
    }
}
